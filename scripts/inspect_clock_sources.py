#!/usr/bin/env python3
"""Compare AFDX source intervals from two OMNeT++ text vector files."""
import argparse
from pathlib import Path
from statistics_vectors import read_named_vectors

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BEFORE = ROOT / 'simulations/results/clock-drift-check/ClockDriftCheck-#0.vec'
DEFAULT_AFTER = ROOT / 'simulations/results/clock-source-check/ClockDriftCheck-#0.vec'
VECTORS = [('1000', '+100 ppm'), ('1100', '-100 ppm'), ('1200', '0 ppm')]


def read_vectors(path):
    names = {f'sourceCreationTime[vl=0x{vl}]:vector' for vl, _ in VECTORS}
    return {name: [time for time, _ in samples]
            for name, samples in read_named_vectors(path, names).items()}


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
        name = f'sourceCreationTime[vl=0x{vl}]:vector'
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
