"""Read AFDX text vectors with canonical names (including pre-refactor results)."""
import re
import shlex
from decimal import Decimal


# Only actively recorded legacy measurements are mapped. Hex VL IDs retain their
# original representation, with an explicit 0x prefix in the new names.
LEGACY_NAMES = [
    (r'E2ELatency_VL([0-9a-f]+)', lambda m: f'endToEndLatency[vl=0x{m[1]}]'),
    (r'ESBagLatency_VL([0-9a-f]+)', lambda m: f'bagWaitTime[vl=0x{m[1]}]'),
    (r'ESSchedulingLatency_VL([0-9a-f]+)', lambda m: f'schedulingLatency[vl=0x{m[1]}]'),
    (r'ESTotalLatency_VL([0-9a-f]+)', lambda m: f'endSystemLatency[vl=0x{m[1]}]'),
    (r'TrafficSource_VL([0-9a-f]+)', lambda m: f'sourceCreationTime[vl=0x{m[1]}]'),
    (r'DroppedFrameQueue_VL([0-9a-f]+)', lambda m: f'queueDrops[vl=0x{m[1]}]'),
    (r'DroppedFrameTraffPol_VL([0-9a-f]+)', lambda m: f'policingDrops[vl=0x{m[1]}]'),
    (r'LatencyAt#ES(\d+)_VL([0-9a-f]+)', lambda m: f'endToEndLatency[vl=0x{m[2]},receiver={m[1]}]'),
    (r'TokenBucketCredit#SW(\d+)_VL([0-9a-f]+)', lambda m: f'tokenCredit[switch={m[1]},vl=0x{m[2]}]'),
    (r'SWQueueingTime#SW(\d+)_VL([0-9a-f]+)', lambda m: f'switchQueueingTime[switch={m[1]},vl=0x{m[2]}]'),
    (r'SWQueueingTime_SW(\d+)', lambda m: f'switchQueueingTime[switch={m[1]}]'),
    (r'SWQueueingTime#Port(\d+)_SW(\d+)', lambda m: f'switchQueueingTime[switch={m[2]},port={m[1]}]'),
    (r'SWQueueingTime#Port(\d+)#SW(\d+)_VL([0-9a-f]+)', lambda m: f'switchQueueingTime[switch={m[2]},port={m[1]},vl=0x{m[3]}]'),
    (r'SWQueueLength#Port(\d+)_SW(\d+)', lambda m: f'queueLengthBits[switch={m[2]},port={m[1]}]'),
]


def canonical_name(name):
    for pattern, replacement in LEGACY_NAMES:
        match = re.fullmatch(pattern, name)
        if match:
            return replacement(match) + ':vector'
    return name


def read_vectors(path, wanted=None):
    """Return {(module, canonical_name): [(Decimal(time), Decimal(value)), ...]}.

    Selectors may be names or (module, name) pairs. AFDX aggregate names are now
    owned by the statistics module; legacy ownership was incidental and varied.
    """
    ids, data = {}, {}
    try:
        with path.open(encoding='utf-8') as stream:
            for line in stream:
                if line.startswith('vector '):
                    fields = shlex.split(line)
                    if len(fields) != 5:
                        raise ValueError(f'invalid vector declaration: {line.rstrip()}')
                    key = (fields[2], canonical_name(fields[3]))
                    if wanted is not None and key not in wanted and key[1] not in wanted:
                        continue
                    if fields[4] != 'ETV' or key in data or fields[1] in ids:
                        raise ValueError(f'duplicate or unsupported vector: {key}')
                    ids[fields[1]] = key
                    data[key] = []
                elif line and line[0].isdigit():
                    fields = line.split()
                    if fields[0] in ids:
                        if len(fields) != 4:
                            raise ValueError(f'invalid vector row: {line.rstrip()}')
                        data[ids[fields[0]]].append((Decimal(fields[2]), Decimal(fields[3])))
    except OSError as exc:
        raise ValueError(f'cannot read {path}: {exc}') from exc
    if wanted is not None:
        missing = wanted - set(data) - {key[1] for key in data}
        if missing:
            raise ValueError(f'missing vectors in {path}: {sorted(map(str, missing))}')
    return data


def read_named_vectors(path, names):
    """Select uniquely named aggregate vectors, independent of their owner."""
    result = {}
    for (_, name), samples in read_vectors(path, names).items():
        if name in result:
            raise ValueError(f'duplicate aggregate vector {name} in {path}')
        result[name] = samples
    return result
