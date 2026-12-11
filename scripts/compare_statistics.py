#!/usr/bin/env python3
"""Check that a statistics refactor preserves master's raw observations.

Usage: compare_statistics.py MASTER.vec REFACTORED.vec
Only the documented drop, occupancy-initialization and token-deficit corrections
are allowed. Existing queueinglib/INET vectors are checked with their module path.
"""
import argparse
from pathlib import Path
from statistics_vectors import read_vectors


def keyed_vectors(path):
    result = {}
    for (module, name), samples in read_vectors(path).items():
        key = name if '[' in name and name.endswith(']:vector') else (module, name)
        if key in result:
            raise ValueError(f'duplicate aggregate vector: {key}')
        result[key] = samples
    return result


def compare(before, after):
    old, new = keyed_vectors(before), keyed_vectors(after)
    observations = 0
    for key, samples in old.items():
        if key not in new:
            raise ValueError(f'missing vector: {key}')
        actual = new[key]
        expected = samples
        if isinstance(key, str) and key.startswith('queueLengthBits['):
            if not actual or actual[0] != (0, 0):
                raise ValueError(f'missing initial zero: {key}')
            actual = actual[1:]
        elif isinstance(key, str) and key.startswith(('queueDrops[', 'policingDrops[')):
            expected = [(time, 1) for time, _ in samples]
        elif isinstance(key, str) and key.startswith('tokenCredit['):
            expected, deficits = [], []
            i = 0
            while i < len(samples):
                time, value = samples[i]
                if value < 0:
                    if i + 1 >= len(samples) or not expected or samples[i + 1] != expected[-1]:
                        raise ValueError(f'invalid legacy token deficit sequence: {key}')
                    deficits.append((time, -value))
                    i += 2  # artificial negative credit and restoration sample
                else:
                    expected.append((time, value))
                    i += 1
            if deficits != new.get(key.replace('tokenCredit[', 'tokenDeficit['), []):
                raise ValueError(f'token deficit observations changed: {key}')
        if actual != expected:
            raise ValueError(f'observations changed: {key} (expected {len(expected)}, got {len(actual)})')
        observations += len(expected)
    return len(old), observations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('master', type=Path)
    parser.add_argument('refactored', type=Path)
    args = parser.parse_args()
    try:
        vectors, observations = compare(args.master, args.refactored)
    except ValueError as exc:
        parser.exit(1, f'Error: {exc}\n')
    print(f'PASS: {vectors} vectors, {observations} observations; only documented corrections allowed.')


if __name__ == '__main__':
    main()
