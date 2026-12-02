#!/usr/bin/env python3
"""Compare AFDX source intervals from two OMNeT++ text vector files."""
import argparse
import shlex
from decimal import Decimal
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BEFORE = ROOT / 'simulations/results/clock-drift-check/ClockDriftCheck-#0.vec'
DEFAULT_AFTER = ROOT / 'simulations/results/clock-source-check/ClockDriftCheck-#0.vec'
VECTORS = [('1000', '+100 ppm'), ('1100', '-100 ppm'), ('1200', '0 ppm')]


def read_vectors(path):
    names = {f'TrafficSource_VL{vl}' for vl, _ in VECTORS}
    ids = {}
    samples = {name: [] for name in names}
    try:
        with path.open(encoding='utf-8') as stream:
            for line in stream:
                if line.startswith('vector '):
                    parts = shlex.split(line)
                    if len(parts) >= 5 and parts[3] in names:
                        if parts[3] in ids.values():
                            raise ValueError(f'duplicate vector {parts[3]} in {path}')
                        if parts[4] != 'ETV':
                            raise ValueError(f'expected ETV columns for {parts[3]}, got {parts[4]}')
                        ids[parts[1]] = parts[3]
                elif line and line[0].isdigit():
                    parts = line.split()
                    if parts[0] in ids:
                        if len(parts) != 4:
                            raise ValueError(f'invalid vector data row in {path}: {line.rstrip()}')
                        samples[ids[parts[0]]].append(Decimal(parts[2]))
    except OSError as exc:
        raise ValueError(f'cannot read {path}: {exc}') from exc
    missing = names - set(ids.values())
    if missing:
        raise ValueError(f'missing vectors in {path}: {", ".join(sorted(missing))}')
    return samples


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--before', type=Path, default=DEFAULT_BEFORE, help='vector file before source clock integration')
    parser.add_argument('--after', type=Path, default=DEFAULT_AFTER, help='vector file after source clock integration')
    parser.add_argument('--intervals', type=int, default=4, help='number of intervals to show per vector (default: 4)')
    args = parser.parse_args()
    if args.intervals < 1:
        parser.error('--intervals must be at least 1')
    try:
        before, after = read_vectors(args.before), read_vectors(args.after)
    except (ValueError, ArithmeticError) as exc:
        parser.exit(1, f'Error: {exc}\n')
    print('Times are simulation timestamps at AFDXMarshall, in milliseconds.')
    print('Intervals are differences between consecutive timestamps, in milliseconds.\n')
    print(f'Before: {args.before}\nAfter:  {args.after}')
    for index, (vl, drift) in enumerate(VECTORS):
        name = f'TrafficSource_VL{vl}'
        b, a = before[name], after[name]
        print(f'\nESGroup[{index}]  {name}  configured drift: {drift}')
        print(f'  Recorded points: before {len(b)}, after {len(a)}')
        print(f'  {"interval":>8}  {"before (ms)":>16}  {"after (ms)":>16}')
        count = min(args.intervals, len(b)-1, len(a)-1)
        if count <= 0:
            print('  Not enough samples to calculate an interval.')
            continue
        for i in range(count):
            b_ms = (b[i+1]-b[i])*1000
            a_ms = (a[i+1]-a[i])*1000
            print(f'  {i+1:>8}  {b_ms:>16.9f}  {a_ms:>16.9f}')
        print(f'  First two after timestamps: {a[0]*1000:.9f} ms, {a[1]*1000:.9f} ms')
    print('\nPositive drift should shorten the simulation interval; negative drift should lengthen it.')
    print('The displayed drift labels describe the original ClockDriftCheck configuration.')


if __name__ == '__main__':
    main()
