#!/usr/bin/env python3
"""Print a human-readable AFDX report for a directory of .sca/.vec results.

Examples:
    python3 scripts/report_statistics.py simulations/results/auto-network
    python3 scripts/report_statistics.py simulations/results --recursive --vl 0x1000
    python3 scripts/report_statistics.py RESULTS --section switch --switch 0

Edit statistics_report.py for file parsing; edit the small report functions below
for presentation. Only the Python standard library is needed.
"""
import argparse
import os
from pathlib import Path
import sys

from statistics_report import load_results

TIME_SCALES = {'s': 1, 'ms': 1_000, 'us': 1_000_000, 'ns': 1_000_000_000}


def number(value, scale=1):
    if value is None:
        return 'n/a'
    return f'{value * scale:,.3f}'.rstrip('0').rstrip('.')


def value(measurement, mode):
    return measurement.value(mode) if measurement is not None else None


class Terminal:
    """Format plain columns first so ANSI escapes never affect their alignment."""

    def __init__(self, stream, color):
        self.stream = stream
        self.color = color == 'always' or (
            color == 'auto' and stream.isatty() and 'NO_COLOR' not in os.environ)

    def line(self, text=''):
        print(text, file=self.stream)

    def heading(self, text):
        self.line()
        self.line(f'\033[1;36m{text}\033[0m' if self.color else text)
        self.line('=' * len(text))

    def warning(self, text):
        text = 'Note: ' + text
        self.line(f'\033[33m{text}\033[0m' if self.color else text)

    def table(self, headers, rows):
        rows = [[str(cell) for cell in row] for row in rows]
        widths = [max([len(header)] + [len(row[i]) for row in rows]) for i, header in enumerate(headers)]
        for row in [headers, ['-' * width for width in widths], *rows]:
            self.line('  '.join(cell.ljust(width) for cell, width in zip(row, widths)).rstrip())


def latency_columns(measurement, scale):
    return [number(value(measurement, 'count'))] + [
        number(value(measurement, mode), scale) for mode in ('min', 'mean', 'max', 'stddev')]


def latency_headers(unit):
    return ['Samples', f'Min ({unit})', f'Avg ({unit})', f'Max ({unit})', f'Stddev ({unit})']


def drop_count(run, metric, vl, switch=None):
    """Do not turn an absent location series into zero unless the VL total is 0.

    Queue drops have per-port detail, while policing drops have per-switch
    detail. Sum only that one level; never add a pooled series to its children.
    """
    total = value(run.get(metric, vl=vl), 'count')
    if switch is None:
        return total
    direct = value(run.get(metric, vl=vl, switch=switch), 'count')
    if direct is not None:
        return direct
    details = [measurement.value('count') for key, measurement in run.results.items()
               if key.metric == metric and key.dimension('vl') == vl
               and key.dimension('switch') == switch and key.dimension('port') is not None]
    if details and all(count is not None for count in details):
        return sum(details)
    return 0 if total == 0 else None


def report_latencies(out, run, vl, scale, unit):
    rows = [[label, *latency_columns(run.get(metric, vl=vl), scale)] for metric, label in [
        ('bagWaitTime', 'BAG wait'), ('endSystemLatency', 'End-system latency'),
        ('schedulingLatency', 'Scheduling latency')]]
    out.table(['Latency', *latency_headers(unit)], rows)


def report_vl_switches(out, run, vl, switches, scale, unit):
    observed = run.dimension_values('switch', vl=vl)
    if switches is not None:
        observed = [switch for switch in observed if switch in switches]
    out.line()
    out.line('Observed Switch A locations (not an ordered route):')
    if not observed:
        out.line('  No matching switch measurements recorded.')
        return
    rows = []
    for switch in observed:
        queue = run.get('switchQueueingTime', switch=switch, vl=vl)
        ports = run.dimension_values('port', switch=switch, vl=vl)
        rows.append([f'A[{switch}]', ','.join(ports) or 'n/a', number(value(queue, 'count')),
                     number(drop_count(run, 'queueDrops', vl, switch)),
                     number(drop_count(run, 'policingDrops', vl, switch)),
                     *[number(value(queue, mode), scale) for mode in ('min', 'mean', 'max')]])
    out.table(['Switch', 'Observed ports', 'Queue obs', 'Queue drops', 'Policy drops',
               f'Q min ({unit})', f'Q avg ({unit})', f'Q max ({unit})'], rows)
    out.line()
    out.line('Token observations (bits; avg is an event-sample mean):')
    rows = []
    for switch in observed:
        for metric, label in [('tokenCredit', 'Credit'), ('tokenDeficit', 'Deficit')]:
            measurement = run.get(metric, switch=switch, vl=vl)
            count = value(measurement, 'count')
            drops = drop_count(run, 'policingDrops', vl, switch)
            if count is None and metric == 'tokenDeficit':
                # A deficit is measured once per recorded policing rejection.
                count = drops if measurement is not None or drops == 0 else None
            rows.append([f'A[{switch}]', label, number(count),
                         *[number(value(measurement, mode)) for mode in ('min', 'mean', 'max', 'last')]])
    out.table(['Switch', 'Measurement', 'Samples', 'Min (bit)', 'Avg (bit)', 'Max (bit)', 'Last (bit)'], rows)


def report_receivers(out, run, vl, scale, unit):
    out.line()
    out.line('Receiver end systems and end-to-end latency:')
    receivers = run.dimension_values('receiver', vl=vl)
    pooled = run.get('endToEndLatency', vl=vl)
    rows = [[f'ES[{receiver}]', *latency_columns(run.get('endToEndLatency', vl=vl, receiver=receiver), scale)]
            for receiver in receivers]
    if pooled is not None:
        rows.append(['Pooled receivers', *latency_columns(pooled, scale)])
    if rows:
        out.table(['Receiver', *latency_headers(unit)], rows)
    else:
        out.line('  No receiver measurements recorded.')


def report_vl(out, run, vl, switches, scale, unit):
    out.heading(f'VL {vl}')
    source = run.get('sourceCreationTime', vl=vl)
    systems = sorted(run.source_systems.get(vl, []), key=int)
    out.line(f'Generated AFDX frames: {number(value(source, "count"))}'
             f' | Source ES: {", ".join(systems) or "n/a"}'
             f' | Queue drops: {number(drop_count(run, "queueDrops", vl))}'
             f' | Policy drops: {number(drop_count(run, "policingDrops", vl))}')
    if source is not None and source.vector is not None and source.vector.count:
        out.line(f'Observed generation span: {source.vector.first_time:.6f} .. {source.vector.last_time:.6f} s')
    out.line()
    report_latencies(out, run, vl, scale, unit)
    report_vl_switches(out, run, vl, switches, scale, unit)
    report_receivers(out, run, vl, scale, unit)


def report_switch(out, run, switch, scale, unit):
    out.heading(f'Switch A[{switch}] - all VLs')
    pooled = run.get('switchQueueingTime', switch=switch)
    out.table(['Queueing time', *latency_headers(unit)],
              [['All output ports', *latency_columns(pooled, scale)]])
    ports = run.dimension_values('port', switch=switch)
    if not ports:
        out.line('No output-port measurements recorded.')
        return
    out.line()
    out.line('Output ports (occupancy excludes frames already handed to the MAC):')
    rows = []
    for port in ports:
        occupancy = run.get('queueLengthBits', switch=switch, port=port)
        queue = run.get('switchQueueingTime', switch=switch, port=port)
        rows.append([port, *[number(value(occupancy, mode)) for mode in ('min', 'timeavg', 'max')],
                     number(value(queue, 'count')),
                     *[number(value(queue, mode), scale) for mode in ('min', 'mean', 'max')]])
    out.table(['Port', 'Min (bit)', 'Time avg (bit)', 'Max (bit)', 'Queue obs',
               f'Q min ({unit})', f'Q avg ({unit})', f'Q max ({unit})'], rows)


def report_run(out, run, args):
    scale, unit = TIME_SCALES[args.time_unit], args.time_unit
    out.heading(f'Run: {run.run_id}')
    out.line(f'Collector: {run.collector} | Files: {len(run.files)}')
    details = [f'{key}={run.attributes[key]}' for key in ('configname', 'seedset', 'repetition')
               if key in run.attributes]
    if details:
        out.line(' | '.join(details))
    if 'warmup-period' in run.config:
        out.line(f'Configured warmup period: {run.config["warmup-period"]}')
    out.line('Coverage: switch statistics = network A; end-system/scheduling latency = MAC A.')
    out.line('n/a = not recorded or unavailable. A recorded zero is displayed as 0.')
    out.line('Counts describe recorded observations; warmup/recording filters may exclude frames.')
    out.line('Queue obs count output-queue visits, not unique packets (multicast may visit several ports).')
    out.line('Pooled receiver statistics overlap receiver rows; their counts may exceed generated frames.')
    out.line('Scalar summaries take precedence; vectors supply missing summaries. .vci indexes are not needed.')
    for warning in run.warnings:
        out.warning(warning)
    if args.vl:
        out.line('Switch-wide summaries still include all VLs; --vl filters VL profiles only.')
    vls = run.dimension_values('vl')
    if args.vl:
        vls = [vl for vl in vls if vl in args.vl]
    switches = run.dimension_values('switch')
    if args.switch is not None:
        switches = [switch for switch in switches if switch in args.switch]
    if args.section in ('all', 'vl'):
        if not vls:
            out.line('No matching VL measurements recorded.')
        for vl in vls:
            report_vl(out, run, vl, args.switch, scale, unit)
    if args.section in ('all', 'switch'):
        if not switches:
            out.line('No matching switch measurements recorded.')
        for switch in switches:
            report_switch(out, run, switch, scale, unit)


def vl_argument(text):
    try:
        value = int(text, 16)
        if value < 0:
            raise ValueError
        return hex(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError('VL must be a hexadecimal ID, e.g. 0x1000') from exc


def switch_argument(text):
    try:
        value = int(text)
        if value < 0:
            raise ValueError
        return str(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError('switch must be a non-negative decimal index') from exc


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('directory', type=Path, help='directory containing text .sca/.vec results')
    parser.add_argument('--recursive', action='store_true', help='include result files in subdirectories')
    parser.add_argument('--run', help='include only run IDs containing this text; runs are never pooled')
    parser.add_argument('--vl', action='append', type=vl_argument, help='show this VL profile (hex; repeatable)')
    parser.add_argument('--switch', action='append', type=switch_argument, help='show this switch (decimal; repeatable)')
    parser.add_argument('--section', choices=['all', 'vl', 'switch'], default='all')
    parser.add_argument('--time-unit', choices=TIME_SCALES, default='us', help='latency unit (default: us)')
    parser.add_argument('--color', choices=['auto', 'always', 'never'], default='auto',
                        help='auto colors terminals only and respects NO_COLOR')
    args = parser.parse_args()
    try:
        runs = load_results(args.directory.expanduser(), args.recursive)
        if args.run:
            runs = [run for run in runs if args.run in run.run_id]
        if not runs:
            raise ValueError('no runs match --run')
        if args.vl and not any(vl in run.dimension_values('vl') for run in runs for vl in args.vl):
            raise ValueError('none of the requested VLs have recorded measurements')
        if args.switch is not None and not any(switch in run.dimension_values('switch')
                                              for run in runs for switch in args.switch):
            raise ValueError('none of the requested switches have recorded measurements')
        out = Terminal(sys.stdout, args.color)
        for run in runs:
            report_run(out, run, args)
        sys.stdout.flush()
    except BrokenPipeError:
        # A pager/head may stop early; avoid another error during final flush.
        with open(os.devnull, 'w') as sink:
            os.dup2(sink.fileno(), sys.stdout.fileno())
    except (OSError, ValueError) as exc:
        parser.exit(1, f'Error: {exc}\n')


if __name__ == '__main__':
    main()
