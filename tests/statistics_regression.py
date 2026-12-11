#!/usr/bin/env python3
"""Integration check against a separately built master checkout.

Source OMNeT++'s setenv first, then:
  python3 tests/statistics_regression.py --baseline-root /path/to/master
Both checkouts must already have debug builds. Results/logs stay in --output.
"""
import argparse
from collections import defaultdict
from decimal import Decimal
import filecmp
import math
from pathlib import Path
import re
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
from compare_statistics import compare
from statistics_vectors import read_vectors
from summarize_statistics import read_summaries

SCENARIOS = [
    ('clock', 'ClockDriftCheck', []),
    ('bag', 'BagDriftCheck', []),
    ('random', 'RandomDriftCheck', []),
    ('switch', 'SwitchClockDriftCheck', []),
    ('policing', 'BagDriftCheck', ['--**.ESGroup[0].afdxMarshall[0].sigma=100']),
    ('b-only', 'BagDriftCheck', ['--**.ESGroup[*].redundancyController.copyToLinkA=false']),
]


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def run(root, config, overrides, output, extra=None):
    output.mkdir(parents=True, exist_ok=True)
    command = [str(root / 'src/afdx_dbg'), '-u', 'Cmdenv', '-n',
               '../src:../third_party/queueinglib:../third_party/inet/src',
               '-f', 'ClockDrift.ini', '-c', config, '--cmdenv-express-mode=true',
               f'--result-dir={output}', '--fingerprint=0000-0000/etplnckr',
               *overrides, *(extra or [])]
    result = subprocess.run(command, cwd=root / 'simulations', text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (output / 'run.log').write_text(result.stdout)
    fingerprints = re.findall(r'calculated: ([0-9a-f-]+/etplnckr)', result.stdout)
    error = re.search(r'<!> Error: (.+)', result.stdout)
    detail = f'\nOMNeT++: {error[1]}' if error else ''
    require(fingerprints and 'Calling finish()' in result.stdout,
            f'run failed in {root}{detail}\nFull log: {output / "run.log"}')
    # A dummy expected fingerprint intentionally fails after the completed run.
    require('Segmentation fault' not in result.stdout and result.returncode in (0, 1),
            f'run crashed; see {output / "run.log"}')
    return fingerprints


def check_summaries(vec):
    data = {name: samples for (module, name), samples in read_vectors(vec).items()
            if module.endswith('.statistics')}
    rows = read_summaries(vec.with_suffix('.sca'))
    require(rows, 'no scalar summaries')
    for row in rows:
        dims = ','.join(f'{key}={row[key]}' for key in ['vl', 'switch', 'port', 'receiver'] if key in row)
        # Switch/port dimensions precede VL in switch statistics.
        if row['metric'] in ('switchQueueingTime', 'queueLengthBits', 'tokenCredit', 'tokenDeficit') or 'switch' in row:
            dims = ','.join(f'{key}={row[key]}' for key in ['switch', 'port', 'vl'] if key in row)
        name = f'{row["metric"]}[{dims}]:vector'
        samples = data.get(name, [])
        values = [float(value) for _, value in samples]
        if 'count' in row:
            require(int(row['count']) == len(values), f'bad count: {name}')
        if values:
            expected = {'min': min(values), 'max': max(values), 'mean': statistics.mean(values)}
            if len(values) > 1:
                expected['stddev'] = statistics.stdev(values)
            for mode, value in expected.items():
                if mode in row:
                    require(math.isclose(float(row[mode]), value, rel_tol=1e-10, abs_tol=1e-15),
                            f'bad {mode}: {name}')
        if row['metric'] == 'queueLengthBits':
            require(samples and samples[0] == (0, 0), f'no initial occupancy: {name}')
            area = Decimal(0)
            end = Decimal('0.1')  # all configurations run for 100 ms
            for i, (time, value) in enumerate(samples):
                next_time = samples[i + 1][0] if i + 1 < len(samples) else end
                area += (next_time - time) * value
            require(math.isclose(float(row['timeavg']), float(area / end), rel_tol=1e-10, abs_tol=1e-15),
                    f'bad time average: {name}')
    # Each drop must also occur in exactly one detailed location stream.
    for metric in ('queueDrops', 'policingDrops'):
        totals, details = defaultdict(list), defaultdict(list)
        for (_, name), samples in read_vectors(vec).items():
            if not name.startswith(metric + '['):
                continue
            vl = re.search(r'vl=(0x[0-9a-f]+)', name)[1]
            (details if 'switch=' in name else totals)[vl].extend(samples)
            require(all(value == 1 for _, value in samples), f'invalid drop payload: {name}')
        for vl, samples in totals.items():
            require(sorted(samples) == sorted(details[vl]), f'drop locations do not add up: {vl}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline-root', type=Path, required=True)
    parser.add_argument('--output', type=Path, default=Path('/tmp/afdx-statistics-regression'))
    args = parser.parse_args()
    args.output = args.output.resolve()
    baseline = args.baseline_root.resolve()
    require(baseline != ROOT, '--baseline-root must point to a separate master checkout')
    for root in (baseline, ROOT):
        require((root / 'src/afdx_dbg').is_file(),
                f'missing debug executable: {root / "src/afdx_dbg"}; build this checkout first')
        require((root / 'simulations/ClockDrift.ini').is_file(),
                f'missing simulation configuration: {root / "simulations/ClockDrift.ini"}')
    require(not filecmp.cmp(baseline / 'src/afdx_dbg', ROOT / 'src/afdx_dbg', shallow=False),
            'master and refactored executables are identical. The baseline needs its own build, '
            'using master sources. A copied refactored executable cannot run master NED files. '
            f'Rebuild with: make -C {baseline / "src"} MODE=debug -B -j4 '
            '(after sourcing OMNeT++ setenv).')
    for label, config, overrides in SCENARIOS:
        olddir, newdir = args.output / label / 'master', args.output / label / 'refactored'
        old = run(args.baseline_root.resolve(), config, overrides, olddir)
        new = run(ROOT, config, overrides, newdir)
        require(old == new, f'event/RNG fingerprint changed: {label}: {old} -> {new}')
        vectors, points = compare(olddir / f'{config}-#0.vec', newdir / f'{config}-#0.vec')
        check_summaries(newdir / f'{config}-#0.vec')
        print(f'PASS {label}: fingerprint {new[0]}, {vectors} vectors / {points} observations', flush=True)
    # Unmodified master aborts on its first queue drop: txQueue is scalar,
    # so txQueue.getIndex() throws. Check this repaired path against itself with
    # signal recording disabled, and independently validate every drop summary.
    overrides = ['--**.SwitchA[*].switchPort[*].txQueue.capacity=1']
    enabled = args.output / 'queue-full' / 'refactored'
    disabled = args.output / 'queue-full' / 'recording-disabled'
    fingerprint = run(ROOT, 'BagDriftCheck', overrides, enabled)
    silent = run(ROOT, 'BagDriftCheck', overrides + ['--**.statistic-recording=false'], disabled)
    require(fingerprint == silent, 'recording changed saturated-queue behavior')
    vec = enabled / 'BagDriftCheck-#0.vec'
    check_summaries(vec)
    rows = read_summaries(vec.with_suffix('.sca'))
    require(any(row['metric'] == 'queueDrops' and int(row.get('count', 0)) > 0 for row in rows),
            'saturation scenario did not exercise queue drops')
    print(f'PASS queue-full: {fingerprint[0]}, drop counts/locations; recording has no effect')
    output = args.output / 'repeat'
    run(ROOT, 'BagDriftCheck', [], output, ['--repeat=2', '--seed-set=0', '-r', '0,1'])
    first = read_vectors(output / 'BagDriftCheck-#0.vec')
    second = read_vectors(output / 'BagDriftCheck-#1.vec')
    require(first == second, 'collector leaked state between runs in one process')
    print('PASS repeat: identical seeded runs in one process')


if __name__ == '__main__':
    try:
        main()
    except (AssertionError, OSError, ValueError) as exc:
        sys.exit(f'Error: {exc}')
