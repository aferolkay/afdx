#!/usr/bin/env python3
"""Show BAG release timestamps and queue wait times from an OMNeT++ vector file."""
import argparse
import shlex
from decimal import Decimal
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_RESULT = ROOT / 'simulations/results/bag-drift-check/BagDriftCheck-#0.vec'
VECTORS = [('1000', '+100 ppm'), ('1100', '-100 ppm'), ('1200', '0 ppm')]


def read_vectors(path):
    wanted = {f'ESBagLatency_VL{vl}' for vl, _ in VECTORS}
    ids, samples = {}, {name: [] for name in wanted}
    try:
        with path.open(encoding='utf-8') as stream:
            for line in stream:
                if line.startswith('vector '):
                    fields = shlex.split(line)
                    if len(fields) >= 5 and fields[3] in wanted:
                        if fields[3] in ids.values():
                            raise ValueError(f'duplicate vector {fields[3]} in {path}')
                        if fields[4] != 'ETV':
                            raise ValueError(f'expected ETV columns for {fields[3]}, got {fields[4]}')
                        ids[fields[1]] = fields[3]
                elif line and line[0].isdigit():
                    fields = line.split()
                    if fields[0] in ids:
                        if len(fields) != 4:
                            raise ValueError(f'invalid vector row in {path}: {line.rstrip()}')
                        samples[ids[fields[0]]].append((Decimal(fields[2]), Decimal(fields[3])))
    except OSError as exc:
        raise ValueError(f'cannot read {path}: {exc}') from exc
    missing = wanted - set(ids.values())
    if missing:
        raise ValueError(f'missing vectors in {path}: {", ".join(sorted(missing))}')
    return samples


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
        name = f'ESBagLatency_VL{vl}'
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
