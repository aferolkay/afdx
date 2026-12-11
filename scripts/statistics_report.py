"""Load AFDX text results for the terminal report, without retaining raw samples.

Scalar summaries are authoritative. Vectors supply quantities that were not
recorded as scalars (credit means, occupancy minima, timestamps, etc.). The .vci
file is an index of .vec, so it contains no additional measurements to load.
"""
from dataclasses import dataclass, field
import math
from pathlib import Path
import re
import shlex


@dataclass(frozen=True)
class MetricKey:
    metric: str
    dimensions: tuple[tuple[str, str], ...]

    def dimension(self, name):
        return dict(self.dimensions).get(name)


def metric_key(name):
    """Split metric[dimension=value,...]:mode; dimension order is immaterial."""
    match = re.fullmatch(r'(\w+)\[([^]]+)\]:(\w+)', name)
    if not match:
        return None
    metric, text, mode = match.groups()
    dimensions = {}
    for item in text.split(','):
        key, separator, value = item.partition('=')
        if not separator or not key or not value or key in dimensions:
            raise ValueError(f'invalid result dimensions: {name}')
        if key == 'vl':
            value = hex(int(value, 16))
        dimensions[key] = value
    return MetricKey(metric, tuple(sorted(dimensions.items()))), mode


@dataclass
class VectorSummary:
    """Online mean/variance uses constant memory regardless of vector length."""
    count: int = 0
    mean: float = 0.0
    minimum: float = math.inf
    maximum: float = -math.inf
    squared_deviations: float = 0.0
    first_time: float | None = None
    last_time: float | None = None
    last_value: float | None = None

    def add(self, time, value):
        if not math.isfinite(time) or not math.isfinite(value):
            raise ValueError('non-finite time or value in AFDX vector')
        if self.last_time is not None and time < self.last_time:
            raise ValueError('AFDX vector timestamps are not in ascending order')
        self.count += 1
        delta = value - self.mean
        self.mean += delta / self.count
        self.squared_deviations += delta * (value - self.mean)
        self.minimum = min(self.minimum, value)
        self.maximum = max(self.maximum, value)
        if self.first_time is None:
            self.first_time = time
        self.last_time, self.last_value = time, value

    def value(self, name):
        if name == 'count':
            return self.count
        if not self.count:
            return None
        return {
            'mean': self.mean, 'min': self.minimum, 'max': self.maximum,
            'last': self.last_value, 'sum': self.mean * self.count,
            'stddev': math.sqrt(max(0.0, self.squared_deviations) / (self.count - 1))
            if self.count > 1 else None,
        }.get(name)


@dataclass
class Measurement:
    scalars: dict[str, float] = field(default_factory=dict)
    vector: VectorSummary | None = None

    def value(self, name):
        scalar = self.scalars.get(name)
        if scalar is not None and math.isfinite(scalar):
            return scalar
        return self.vector.value(name) if self.vector is not None else None


@dataclass
class RunResults:
    run_id: str
    attributes: dict[str, str] = field(default_factory=dict)
    config: dict[str, str] = field(default_factory=dict)
    results: dict[MetricKey, Measurement] = field(default_factory=dict)
    files: set[Path] = field(default_factory=set)
    source_systems: dict[str, set[str]] = field(default_factory=dict)
    warnings: list[str] = field(default_factory=list)
    collector: str | None = None
    _records: set[tuple[MetricKey, str]] = field(default_factory=set, repr=False)

    def get(self, metric, **dimensions):
        normalized = {key: hex(int(str(value), 16)) if key == 'vl' else str(value)
                      for key, value in dimensions.items()}
        return self.results.get(MetricKey(metric, tuple(sorted(normalized.items()))))

    def dimension_values(self, dimension, **filters):
        values = {key.dimension(dimension) for key in self.results
                  if all(key.dimension(name) == value for name, value in filters.items())}
        return sorted(values - {None}, key=lambda value: int(value, 16) if dimension == 'vl' else int(value))

    def register(self, module, key, mode):
        if self.collector is not None and self.collector != module:
            raise ValueError(f'run {self.run_id} has multiple statistics collectors; cannot combine them')
        self.collector = module
        if (key, mode) in self._records:
            raise ValueError(f'duplicate result for run {self.run_id}: {key.metric}{dict(key.dimensions)}:{mode}; '
                             'remove copied result files from the input directory')
        self._records.add((key, mode))
        return self.results.setdefault(key, Measurement())


def _selected_result(module, name):
    if not module.endswith('.statistics'):
        return None
    return metric_key(name)


def _read_file(path, runs):
    run = None
    current_statistic = None
    vector_ids = {}
    metadata = True
    columns_by_id = {}
    with path.open(encoding='utf-8') as stream:
        for line_number, line in enumerate(stream, 1):
            try:
                # The large numeric portion needs no shell-style text parsing.
                if line[:1].isdigit():
                    cells = line.split()
                    vector = vector_ids.get(cells[0])
                    if vector is not None:
                        columns = columns_by_id[cells[0]]
                        if len(cells) != len(columns) + 1:
                            raise ValueError('invalid vector data row')
                        vector.add(float(cells[1 + columns.index('T')]), float(cells[1 + columns.index('V')]))
                    continue
                cells = shlex.split(line, comments=True)
                if not cells:
                    continue
                tag = cells[0]
                if tag == 'run':
                    run = runs.setdefault(cells[1], RunResults(cells[1]))
                    run.files.add(path)
                    current_statistic, vector_ids, columns_by_id, metadata = None, {}, {}, True
                    continue
                if tag in ('version', 'file'):
                    continue
                if run is None:
                    raise ValueError('result record appears before a run declaration')
                if tag == 'attr' and metadata and len(cells) >= 3:
                    run.attributes[cells[1]] = cells[2]
                elif tag == 'config' and len(cells) >= 3:
                    run.config[cells[1]] = cells[2]
                elif tag == 'par':
                    metadata = False
                    current_statistic = None
                    source = re.search(r'\.ESGroup\[(\d+)\]\.afdxMarshall\[\d+\]$', cells[1])
                    if source and cells[2] == 'virtualLinkId':
                        vl = hex(int(cells[3], 0))
                        run.source_systems.setdefault(vl, set()).add(source[1])
                elif tag in ('scalar', 'statistic', 'vector'):
                    metadata = False
                    current_statistic = None
                    if tag == 'vector':
                        _, vector_id, module, name, columns = cells
                    else:
                        module, name = cells[1:3]
                    selected = _selected_result(module, name)
                    if selected is None:
                        continue
                    key, mode = selected
                    measurement = run.register(module, key, mode)
                    if tag == 'scalar':
                        measurement.scalars[mode] = float(cells[3])
                    elif tag == 'statistic':
                        current_statistic = measurement
                    else:
                        if columns not in ('ETV', 'TV'):
                            raise ValueError(f'unsupported vector columns: {columns}')
                        if vector_id in vector_ids:
                            raise ValueError(f'duplicate vector ID: {vector_id}')
                        measurement.vector = VectorSummary()
                        vector_ids[vector_id] = measurement.vector
                        columns_by_id[vector_id] = columns
                elif tag == 'field' and current_statistic is not None:
                    current_statistic.scalars[cells[1]] = float(cells[2])
            except (ValueError, IndexError) as exc:
                raise ValueError(f'{path}:{line_number}: {exc}') from exc


def load_results(directory: Path, recursive=False):
    """Join .sca/.vec by run ID; keep independent runs and skip derivative .vci."""
    directory = Path(directory)
    if not directory.is_dir():
        raise ValueError(f'not a directory: {directory}')
    paths = sorted(path for path in (directory.rglob('*') if recursive else directory.iterdir())
                   if path.is_file() and path.suffix in ('.sca', '.vec'))
    if not paths:
        raise ValueError(f'no .sca or .vec files found in {directory}')
    runs = {}
    for path in paths:
        try:
            _read_file(path, runs)
        except UnicodeDecodeError as exc:
            raise ValueError(f'{path}: expected OMNeT++ text results, not a binary/SQLite file') from exc
    loaded = []
    for run in sorted(runs.values(), key=lambda item: item.run_id):
        if not run.results:
            continue
        suffixes = {path.suffix for path in run.files}
        if '.sca' not in suffixes:
            run.warnings.append('No .sca file: occupancy time averages and unrecorded zero-drop counts are unavailable.')
        if '.vec' not in suffixes:
            run.warnings.append('No .vec file: credit means/last values and occupancy minima may be unavailable.')
        mismatches = sum(measurement.vector is not None and 'count' in measurement.scalars
                         and measurement.vector.count != measurement.scalars['count']
                         for measurement in run.results.values())
        if mismatches:
            run.warnings.append(f'{mismatches} scalar/vector counts differ; vectors may be partial or filtered. '
                                'Recorded scalar summaries take precedence.')
        loaded.append(run)
    if not loaded:
        raise ValueError('no AFDX collector statistics found (expected results under <network>.statistics)')
    return loaded
