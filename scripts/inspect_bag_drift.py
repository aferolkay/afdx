#!/usr/bin/env python3
"""Show BAG release timestamps and queue wait times from an OMNeT++ vector file."""
import argparse
from pathlib import Path
from statistics_vectors import read_named_vectors

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_RESULT = ROOT / 'simulations/results/bag-drift-check/BagDriftCheck-#0.vec'
VECTORS = [('1000', '+100 ppm'), ('1100', '-100 ppm'), ('1200', '0 ppm')]


def read_vectors(path):
    names = {f'bagWaitTime[vl=0x{vl}]:vector' for vl, _ in VECTORS}
    return read_named_vectors(path, names)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--file', type=Path, default=DEFAULT_RESULT, help='OMNeT++ vector file')
    parser.add_argument('--rows', type=int, default=5, help='number of releases to show per VL')
    args = parser.parse_args()
    if args.rows < 1:
        parser.error('--rows must be at least 1')
    try:
        data = read_vectors(args.file)
    except (ValueError, ArithmeticError) as exc:
        parser.exit(1, f'Error: {exc}\n')
    print(f'Results: {args.file}')
    print('Times are in simulation milliseconds. Wait is time spent in the regulator.')
    for index, (vl, drift) in enumerate(VECTORS):
        name = f'bagWaitTime[vl=0x{vl}]:vector'
        samples = data[name]
        print(f'\nESGroup[{index}]  {name}  test drift: {drift}; {len(samples)} releases')
        print(f'  {"frame":>5}  {"release (ms)":>16}  {"since previous (ms)":>20}  {"wait (ms)":>14}')
        for i, (time, wait) in enumerate(samples[:args.rows]):
            interval = '-' if i == 0 else f'{(time - samples[i-1][0])*1000:.9f}'
            print(f'  {i+1:>5}  {time*1000:>16.9f}  {interval:>20}  {wait*1000:>14.9f}')
        if len(samples) < 2:
            print('  Not enough samples to calculate a release interval.')
    print('\nDrift labels and the 4 ms BAG correspond to the BagDriftCheck configuration.')


if __name__ == '__main__':
    main()
