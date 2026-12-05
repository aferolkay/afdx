#!/usr/bin/env python3
"""Inspect an oscillator's rate changes and BAG releases from an OMNeT++ vector file."""
import argparse
import shlex
from bisect import bisect_right
from decimal import Decimal
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT = ROOT / 'simulations/results/random-drift-check/RandomDriftCheck-#0.vec'
DRIFT = ('AutoNetwork.ESGroup[0].clock.oscillator', 'driftRateChanged:vector')
BAG = ('AutoNetwork.ESGroup[0].redundancyController', 'ESBagLatency_VL1000')


def read_vectors(path):
    wanted = {DRIFT, BAG}
    ids = {}
    data = {key: [] for key in wanted}
    try:
        with path.open(encoding='utf-8') as stream:
            for line in stream:
                if line.startswith('vector '):
                    f = shlex.split(line)
                    if len(f) >= 5 and tuple(f[2:4]) in wanted:
                        key = tuple(f[2:4])
                        if key in ids.values() or f[4] != 'ETV':
                            raise ValueError(f'duplicate or unsupported vector: {key}')
                        ids[f[1]] = key
                elif line and line[0].isdigit():
                    f = line.split()
                    if f[0] in ids:
                        if len(f) != 4:
                            raise ValueError(f'invalid data row: {line.rstrip()}')
                        data[ids[f[0]]].append((Decimal(f[2]), Decimal(f[3])))
    except OSError as exc:
        raise ValueError(f'cannot read {path}: {exc}') from exc
    missing = wanted - set(ids.values())
    if missing:
        raise ValueError(f'missing vectors: {missing}')
    if not data[DRIFT] or len(data[BAG]) < 2:
        raise ValueError('not enough drift readings or BAG releases')
    return data


def average_rate(changes, start, end):
    times = [time for time, _ in changes]
    i = bisect_right(times, start) - 1
    if i < 0:
        raise ValueError('no drift reading at start of interval')
    t, weighted = start, Decimal(0)
    while t < end:
        next_t = min(end, changes[i + 1][0]) if i + 1 < len(changes) else end
        weighted += (next_t - t) * changes[i][1]
        t = next_t
        if i + 1 < len(changes) and changes[i + 1][0] == t:
            i += 1
    return weighted / (end - start)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--file', type=Path, default=DEFAULT)
    parser.add_argument('--rows', type=int, default=6)
    args = parser.parse_args()
    if args.rows < 1:
        parser.error('--rows must be at least 1')
    try:
        data = read_vectors(args.file)
        drift, releases = data[DRIFT], data[BAG]
        averages = [average_rate(drift, releases[i-1][0], releases[i][0])
                    for i in range(1, min(len(releases), args.rows + 1))]
    except (ValueError, ArithmeticError) as exc:
        parser.exit(1, f'Error: {exc}\n')
    print(f'Results: {args.file}')
    print('\nOscillator drift readings (simulation time, rate):')
    for time, rate in drift[:args.rows]:
        print(f'  {time*1000:9.3f} ms  {rate:10.3f} ppm')
    print('\nQueued BAG releases (simulation time):')
    print(f'  {"interval":>8} {"start (ms)":>12} {"end (ms)":>12} {"length (ms)":>14} {"avg drift (ppm)":>16}')
    for i, avg in enumerate(averages, 1):
        start, end = releases[i-1][0], releases[i][0]
        print(f'  {i:>8} {start*1000:>12.6f} {end*1000:>12.6f} {(end-start)*1000:>14.9f} {avg:>16.3f}')
    print('\nAverage drift is time-weighted from the recorded rate changes over each release interval.')
    print('Tick rounding and phase can affect individual intervals; the first release may be off-grid.')


if __name__ == '__main__':
    main()
