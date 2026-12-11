#!/usr/bin/env python3
"""Inspect an oscillator's rate changes and BAG releases from an OMNeT++ vector file."""
import argparse
from bisect import bisect_right
from decimal import Decimal
from pathlib import Path
from statistics_vectors import read_vectors as load_vectors

ROOT = Path(__file__).resolve().parent.parent
DEFAULT = ROOT / 'simulations/results/random-drift-check/RandomDriftCheck-#0.vec'
DRIFT = ('AutoNetwork.ESGroup[0].clock.oscillator', 'driftRateChanged:vector')
BAG = 'bagWaitTime[vl=0x1000]:vector'


def read_vectors(path):
    vectors = load_vectors(path, {DRIFT, BAG})
    bag = [samples for (_, name), samples in vectors.items() if name == BAG]
    if len(bag) != 1:
        raise ValueError('expected one BAG vector for VL 0x1000')
    data = {DRIFT: vectors[DRIFT], BAG: bag[0]}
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
