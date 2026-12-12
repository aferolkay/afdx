#!/usr/bin/env python3
"""Run legacy/copied AutoNetwork and compare every .vec/.sca record exactly.

Source OMNeT++'s setenv first. Results and logs stay in --output-dir; a compact
verification.json records the comparison. No simulation inputs are modified.
The default 10.1 s covers the sources' 10 s lifetime and a drain interval.
"""

import argparse
from collections import Counter
import hashlib
from itertools import zip_longest
import json
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[1]
COPY = ROOT / 'simulations/networks/AutoNetwork'
NETWORK_TYPES = {'afdx.topology.AutoNetwork',
                 'afdx.simulations.networks.AutoNetwork.AutoNetwork'}
VOLATILE_ATTRIBUTES = {'datetime', 'datetimef', 'processid', 'resultdir'}


def normalized_lines(path):
    """Normalize only run identity, output directory and the relocated NED type.

    Preserve the complete body, including module/metric names, recorder
    attributes, parameters, event numbers, timestamps, values and their order.
    No floating point conversion or numeric tolerance is used.
    """
    header = True
    with path.open() as stream:
        for line in stream:
            parts = line.split(maxsplit=2)
            if parts and parts[0] in {'vector', 'par', 'scalar', 'statistic'}:
                header = False
            if header and line.startswith('run '):
                yield 'run <run-id>\n'
            elif header and len(parts) == 3 and (
                parts[0] == 'attr' and parts[1] in VOLATILE_ATTRIBUTES
                or parts[0] == 'config' and parts[1] == 'result-dir'
            ):
                yield f'{parts[0]} {parts[1]} <run-metadata>\n'
            elif header and len(parts) == 3 and parts[:2] in (
                ['attr', 'network'], ['config', 'network']
            ):
                if parts[2].strip() not in NETWORK_TYPES:
                    raise ValueError(f'Unexpected network type in {path}: {line.strip()}')
                yield f'{parts[0]} network <AutoNetwork-type>\n'
            elif line.startswith('par AutoNetwork typename '):
                # This is the one recorded model parameter necessarily changed
                # by placing a copy of the network type in another NED package.
                expected = {f'par AutoNetwork typename "\\"{name}\\""\n' for name in NETWORK_TYPES}
                if line not in expected:
                    raise ValueError(f'Unexpected root typename in {path}: {line.strip()}')
                yield 'par AutoNetwork typename <AutoNetwork-type>\n'
            else:
                yield line


def compare_files(legacy, copied):
    digest = hashlib.sha256()
    records = Counter()
    for number, (before, after) in enumerate(zip_longest(
        normalized_lines(legacy), normalized_lines(copied)
    ), 1):
        if before != after:
            raise ValueError(f'{legacy.suffix} mismatch at line {number}:\n'
                             f'  legacy: {before!r}\n  copy:   {after!r}')
        digest.update(before.encode())
        parts = before.split(maxsplit=1)
        if parts:
            kind = 'sample' if parts[0].isdigit() else parts[0]
            records[kind] += 1
    if not records['vector' if legacy.suffix == '.vec' else 'scalar']:
        raise ValueError(f'No results recorded in {legacy}')
    return {'identical': True, 'normalized_sha256': digest.hexdigest(),
            'records': dict(records), 'legacy': str(legacy), 'copy': str(copied)}


def run(executable, cwd, output, duration, seed):
    output.mkdir(parents=True, exist_ok=True)
    # Both processes use the same NED search path, binary, config, seed and
    # recording settings. Their working directories supply local route files.
    ned_path = ':'.join(str(ROOT / path) for path in
                        ('src', 'simulations', 'third_party/queueinglib', 'third_party/inet/src'))
    command = [str(executable), '-u', 'Cmdenv', '-n', ned_path,
               '-f', 'AutoNetwork.ini', '-c', 'General', '--cmdenv-express-mode=true',
               f'--sim-time-limit={duration}', f'--seed-set={seed}', f'--result-dir={output}']
    with (output / 'run.log').open('w') as log:
        subprocess.run(command, cwd=cwd, stdout=log, stderr=subprocess.STDOUT, check=True)
    return command


def single_result(folder, suffix):
    paths = list(folder.glob(f'*{suffix}'))
    if len(paths) != 1:
        raise ValueError(f'Expected one {suffix} file in {folder}; found {len(paths)}')
    return paths[0]


def recorded_settings(path):
    """Read provenance from the result itself, including in compare-only mode."""
    settings = {}
    with path.open() as stream:
        for line in stream:
            parts = line.split(maxsplit=2)
            if parts and parts[0] == 'vector':
                break
            if len(parts) == 3 and parts[:2] in (
                ['config', 'sim-time-limit'], ['config', 'seed-set'],
                ['attr', 'configname'], ['attr', 'seedset'],
            ):
                settings[parts[1]] = parts[2].strip()
    return settings


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--executable', type=Path, default=ROOT / 'src/afdx_dbg')
    parser.add_argument('--sim-time-limit', default='10.1s')
    parser.add_argument('--seed', type=int, default=0)
    parser.add_argument('--compare-only', action='store_true',
                        help='Compare existing legacy/ and copy/ files without running again')
    args = parser.parse_args()
    output = args.output_dir.resolve()
    report = {'normalization': {
        'run': 'run ID', 'run_attributes': sorted(VOLATILE_ATTRIBUTES),
        'config': ['result-dir'], 'network_type': sorted(NETWORK_TYPES),
        'parameters': ['AutoNetwork typename (qualified network type only)'],
        'policy': 'All other lines must match byte for byte, in order; no numeric tolerance.'},
        'files': {}}
    try:
        if not args.compare_only:
            if output.exists() and any(output.iterdir()):
                raise ValueError(f'Use an empty output directory: {output}')
            report['settings'] = {'sim_time_limit': args.sim_time_limit, 'seed': args.seed,
                                  'config': 'General', 'executable': str(args.executable.resolve())}
            report['commands'] = {}
            for label, cwd in [('legacy', ROOT / 'simulations'), ('copy', COPY)]:
                print(f'Running {label} AutoNetwork...', flush=True)
                report['commands'][label] = run(args.executable.resolve(), cwd, output / label,
                                                args.sim_time_limit, args.seed)
        for suffix in ('.vec', '.sca'):
            report['files'][suffix] = compare_files(single_result(output / 'legacy', suffix),
                                                    single_result(output / 'copy', suffix))
            print(f'PASS {suffix}: {report["files"][suffix]["records"]}', flush=True)
        report['recorded_settings'] = recorded_settings(single_result(output / 'legacy', '.vec'))
        report['inputs_sha256'] = {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                                  for path in [ROOT / 'src/topology/AutoNetwork.ned',
                                               ROOT / 'simulations/AutoNetwork.ini',
                                               ROOT / 'simulations/SW0.txt', ROOT / 'simulations/SW1.txt',
                                               *(COPY / name for name in ('AutoNetwork.ned', 'AutoNetwork.ini',
                                                                         'SW0.txt', 'SW1.txt'))]}
        (output / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f'Error: {exc}\n')
    print(f'All recorded results match exactly. Report: {output / "verification.json"}')


if __name__ == '__main__':
    main()
