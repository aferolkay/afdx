#!/usr/bin/env python3
"""Print AFDX scalar summaries as CSV, with separate dimension columns."""
import argparse
import csv
from pathlib import Path
import re
import shlex
import sys

FIELDS = ['run', 'metric', 'vl', 'switch', 'port', 'receiver',
          'count', 'mean', 'min', 'max', 'stddev', 'timeavg']


def read_summaries(path):
    rows = {}
    run = ''
    current = None
    with path.open(encoding='utf-8') as stream:
        for line in stream:
            if line.startswith('run '):
                run = shlex.split(line)[1]
                current = None
            elif line.startswith(('scalar ', 'statistic ')):
                fields = shlex.split(line)
                kind, module, name = fields[:3]
                current = None
                if not module.endswith('.statistics'):
                    continue
                match = re.fullmatch(r'(\w+)\[([^]]+)\]:(\w+)', name)
                if not match:
                    continue
                metric, dimensions, mode = match.groups()
                row = rows.setdefault((run, metric, dimensions), {'run': run, 'metric': metric})
                row.update(field.split('=', 1) for field in dimensions.split(','))
                if kind == 'scalar':
                    row[mode] = fields[3]
                else:
                    current = row
            elif line.startswith('field ') and current is not None:
                _, mode, value = shlex.split(line)
                if mode in FIELDS:
                    current[mode] = value
    return list(rows.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('file', type=Path, help='OMNeT++ text .sca file')
    parser.add_argument('--metric', help='e.g. endToEndLatency or queueDrops')
    parser.add_argument('--vl', help='hexadecimal VL, e.g. 0x1000')
    args = parser.parse_args()
    try:
        rows = read_summaries(args.file)
    except (OSError, ValueError) as exc:
        parser.exit(1, f'Error: {exc}\n')
    writer = csv.DictWriter(sys.stdout, fieldnames=FIELDS)
    writer.writeheader()
    for row in rows:
        if args.metric and row['metric'] != args.metric:
            continue
        if args.vl and row.get('vl') != args.vl:
            continue
        writer.writerow(row)


if __name__ == '__main__':
    main()
