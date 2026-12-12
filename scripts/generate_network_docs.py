#!/usr/bin/env python3
"""Generate topology SVGs, VL CSVs and PDF references from the checked-in models.

Requires reportlab. Run from any directory:
    python3 scripts/generate_network_docs.py

The diagrams have deliberate layouts for the documented networks. Traffic,
ports, routes and labels are read from NED/INI/routing files, not diagram data.
No simulation configuration or generated model is changed.
"""
import argparse
import csv
import math
from dataclasses import dataclass
from datetime import date
from html import escape
from pathlib import Path
import re

from reportlab.graphics import renderPDF, renderSVG
from reportlab.graphics.shapes import Drawing, Line, Polygon, Rect, String
from reportlab.lib import colors
from reportlab.lib.enums import TA_LEFT
from reportlab.lib.pagesizes import A3, A4, landscape
from reportlab.lib.styles import ParagraphStyle
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import (
    Flowable, PageBreak, Paragraph, SimpleDocTemplate, Spacer, Table, TableStyle,
)

ROOT = Path(__file__).resolve().parents[1]
NETWORKS = ROOT / 'simulations/networks'
INK = colors.HexColor('#183147')
TEAL = colors.HexColor('#087F8C')
BLUE = colors.HexColor('#365DA8')
MUTED = colors.HexColor('#526878')
PALE = colors.HexColor('#EDF5F7')
BORDER = colors.HexColor('#C5D5DF')


@dataclass
class VL:
    identifier: int
    source: int
    stream: int
    payload: str
    bag: str
    offset: str
    arrival: str
    rho: str
    sigma: str
    routes: list


class Model:
    def __init__(self, folder):
        self.folder = folder.resolve()
        self.name = folder.name
        self.ned = (folder / f'{self.name}.ned').read_text()
        self.ini = (folder / f'{self.name}.ini').read_text()
        self.rules = []
        for line in self.ini.splitlines():
            content = line.split('#', 1)[0].strip()
            if '=' in content:
                key, value = content.split('=', 1)
                self.rules.append((key.strip(), value.strip().strip('"')))
        self.es_group = 'ESGroup' if self.name == 'AutoNetwork' else 'ES'
        if self.name == 'AutoNetwork':
            self.es_count = int(self.setting('numberOfEndSystems'))
            self.switch_count = int(self.setting('numberOfSwitches'))
        else:
            self.es_count = int(re.search(r'ES\[(\d+)\]:', self.ned)[1])
            self.switch_count = int(re.search(r'SwitchA\[(\d+)\]:', self.ned)[1])
        self.labels = {i: f'E{i}' for i in range(self.es_count)}
        self.labels.update({int(i): label for i, label in re.findall(r'//\s*\[(\d+)\]\s+(E\d+)\b', self.ned)})
        self.edges = {'A': [], 'B': []}
        endpoint = r'ES\[(\d+)\]\.ethPort([AB])|Switch([AB])\[(\d+)\]\.ethPort\[(\d+)\]'
        for line in self.ned.splitlines() if self.name != 'AutoNetwork' else []:
            line = line.split('//', 1)[0]
            if '<-->' not in line:
                continue
            points = []
            planes = []
            for es, es_plane, plane, switch, port in re.findall(endpoint, line):
                points.append(('E', int(es), None) if es else ('S', int(switch), int(port)))
                planes.append(es_plane or plane)
            if len(points) != 2 or planes[0] != planes[1]:
                raise ValueError(f'unsupported connection: {line}')
            self.edges[planes[0]].append(tuple(points))
        if self.name == 'AutoNetwork':
            # AutoNetwork connects through the INI's connDef array, using the
            # connection index as the switch port index on both planes.
            for i in range(self.es_count + self.switch_count - 1):
                prefix = f'connDef[{i}]'
                entry = int(self.setting(prefix + '.entryIndex'))
                exit = int(self.setting(prefix + '.exitIndex'))
                first = ('E', entry, None) if self.setting(prefix + '.isEntryAnEndsystem') == 'true' else ('S', entry, i)
                second = ('E', exit, None) if self.setting(prefix + '.isExitAnEndsystem') == 'true' else ('S', exit, i)
                for plane in self.edges:
                    self.edges[plane].append((first, second))
        if {frozenset(edge) for edge in self.edges['A']} != {frozenset(edge) for edge in self.edges['B']}:
            raise ValueError('the two redundancy planes are not identical')
        self.neighbors = {}
        self.attached = {}
        for first, second in self.edges['A']:
            for node, peer in ((first, second), (second, first)):
                if node[0] == 'S':
                    self.neighbors[(node[1], node[2])] = peer
                else:
                    self.attached[node[1]] = peer[1]
        self.tables = {}
        self.table_files = set()
        for switch in range(self.switch_count):
            name = self.setting(f'SwitchA[{switch}].switchFabric.router.configTableName')
            base = folder if self.name == 'AutoNetwork' else folder.parents[1]
            path = (base / name).resolve()
            self.table_files.add(path)
            entries = {}
            for line in path.read_text().splitlines():
                match = re.fullmatch(r'\s*(0x[0-9a-fA-F]+)\s*:\s*\{([\d, ]+)\}\s*', line)
                if match:
                    entries[int(match[1], 16)] = [int(p) for p in match[2].split(',')]
            self.tables[switch] = entries
            b_name = self.setting(f'SwitchB[{switch}].switchFabric.router.configTableName')
            if (base / b_name).read_text() != path.read_text():
                raise ValueError('A and B routing tables differ')
        self.vls = []
        for key, identifier in self.rules:
            match = re.search(rf'\.{self.es_group}\[(\d+)\]\.afdxMarshall\[(\d+)\]\.virtualLinkId$', key)
            if not match:
                continue
            source, stream = map(int, match.groups())
            prefix = f'{self.es_group}[{source}].messageSource[{stream}]'
            marshaller = f'{self.es_group}[{source}].afdxMarshall[{stream}]'
            arrival = self.setting(prefix + '.interArrivalTime')
            self.vls.append(VL(
                int(identifier, 0), source, stream,
                self.setting(prefix + '.packetLength'), self.setting(marshaller + '.BAG'),
                self.setting(prefix + '.startTime', arrival), arrival,
                self.setting(marshaller + '.rho'), self.setting(marshaller + '.sigma'),
                self.routes(source, int(identifier, 0)),
            ))
        self.vls.sort(key=lambda vl: vl.identifier)
        self.unique_vls = list({vl.identifier: vl for vl in self.vls}.values())
        self.unused = sorted(set().union(*(table.keys() for table in self.tables.values())) -
                             {vl.identifier for vl in self.vls})

    def setting(self, suffix, default=None):
        name = f'{self.name}.{suffix}'
        for pattern, value in self.rules:
            # NED array brackets are literal; INI asterisks are wildcards.
            regex = re.escape(pattern).replace(r'\*', '.*')
            if re.fullmatch(regex, name):
                return value
        if default is not None:
            return default
        raise ValueError(f'missing INI setting: {name}')

    def routes(self, source, vl):
        paths = []

        def follow(switch, route, seen):
            if switch in seen:
                raise ValueError(f'routing loop for VL {hex(vl)}')
            ports = self.tables[switch].get(vl)
            if ports is None:
                raise ValueError(f'missing route for VL {hex(vl)} at switch {switch}')
            route = route + [('S', switch)]
            for port in ports:
                peer = self.neighbors[(switch, port)]
                if peer[0] == 'E':
                    if peer[1] == source:
                        raise ValueError(f'VL {hex(vl)} routes back to its source')
                    paths.append(route + [('E', peer[1])])
                else:
                    follow(peer[1], route, seen | {switch})

        follow(self.attached[source], [('E', source)], set())
        return sorted(paths, key=lambda path: int(re.search(r'\d+', self.label(path[-1]))[0]))

    def label(self, node):
        kind, index = node[:2]
        return self.labels[index] if kind == 'E' else f'S{index + 1}'


def in_ms(text):
    match = re.fullmatch(r'([\d.eE+-]+)\s*(ns|us|ms|s)', text.strip())
    if not match:
        raise ValueError(f'unsupported time expression: {text}')
    return float(match[1]) * {'ns': 1e-6, 'us': 1e-3, 'ms': 1, 's': 1000}[match[2]]


def compact(value):
    return f'{value:g}'


def arrival_text(text):
    match = re.fullmatch(r'uniform\(([^,]+),\s*([^)]+)\)', text)
    if match:
        return f'U({compact(in_ms(match[1]))}, {compact(in_ms(match[2]))})'
    return f'Periodic {compact(in_ms(text))}'


def rate_kbps(text):
    match = re.fullmatch(r'([\d.eE+-]+)\s*(bps|kbps|Mbps)', text)
    if not match:
        raise ValueError(f'unsupported rate expression: {text}')
    return float(match[1]) * {'bps': .001, 'kbps': 1, 'Mbps': 1000}[match[2]]


def text(drawing, x, y, message, size=13, color=INK, font='DocSans', anchor='middle'):
    drawing.add(String(x, y, message, fontSize=size, fillColor=color, fontName=font, textAnchor=anchor))


def node(drawing, x, y, label, detail, switch=False):
    width, height = (120, 58) if switch else (84, 50)
    drawing.add(Rect(x - width / 2, y - height / 2, width, height, rx=9, ry=9,
                     fillColor=TEAL if switch else colors.white,
                     strokeColor=TEAL if switch else BORDER, strokeWidth=1.5))
    text(drawing, x, y + 4, label, 18, colors.white if switch else INK, 'DocSans-Bold')
    text(drawing, x, y - 14, detail, 11, colors.HexColor('#D8F0F2') if switch else MUTED)


def label(drawing, x, y, message, color=MUTED):
    width = pdfmetrics.stringWidth(message, 'DocSans', 11) + 10
    drawing.add(Rect(x - width / 2, y - 4, width, 15, fillColor=colors.white, strokeColor=None))
    text(drawing, x, y, message, 11, color)


def topology(model):
    if model.name == 'AutoNetwork':
        return auto_topology(model)
    if model.name == 'basicTwoEndSystem':
        drawing = Drawing(1200, 430)
        text(drawing, 600, 400, 'Dual-redundant physical topology', 20, INK, 'DocSans-Bold')
        positions = {'E0': (170, 215), 'E1': (1030, 215), 'A': (600, 310), 'B': (600, 120)}
        for plane, color, dashed in [('A', BLUE, False), ('B', TEAL, True)]:
            sx, sy = positions[plane]
            for x1, y1, x2, y2 in [(215, 215, sx - 61, sy), (sx + 61, sy, 985, 215)]:
                drawing.add(Line(x1, y1, x2, y2, strokeColor=color, strokeWidth=2,
                                 strokeDashArray=[7, 4] if dashed else None))
            label(drawing, sx - 83, sy - 5, 'p0', color)
            label(drawing, sx + 83, sy - 5, 'p1', color)
            node(drawing, sx, sy, f'S1-{plane}', f'Switch{plane}[0]', True)
            text(drawing, 390, sy + 27, 'VL 0x1000', 12, color)
            # Direction marker is on the receiving half of each plane.
            dx, dy = 985 - (sx + 61), 215 - sy
            length = math.hypot(dx, dy)
            ux, uy = dx / length, dy / length
            tx, ty = sx + 61 + dx*.55, sy + dy*.55
            drawing.add(Polygon([tx, ty, tx-ux*11-uy*5, ty-uy*11+ux*5,
                                 tx-ux*11+uy*5, ty-uy*11-ux*5], fillColor=color, strokeColor=None))
        node(drawing, *positions['E0'], 'E0', 'ES[0] - source')
        node(drawing, *positions['E1'], 'E1', 'ES[1] - receiver')
        text(drawing, 600, 35, 'A and B carry copies of the same VL; the receiver checks redundancy.', 13, MUTED)
        return drawing

    drawing = Drawing(1200, 710)
    text(drawing, 600, 685, 'Logical topology - plane A shown', 20, INK, 'DocSans-Bold')
    text(drawing, 600, 662, 'Plane B mirrors every switch, port and link. End systems attach to both planes.', 13, MUTED)
    positions = {
        ('S', 0): (600, 365), ('S', 1): (270, 365), ('S', 2): (930, 365),
        ('S', 3): (350, 165), ('S', 4): (850, 165),
    }
    locations = {
        'E10': (350, 585), 'E8': (450, 585), 'E11': (550, 585),
        'E0': (650, 585), 'E9': (750, 585), 'E1': (850, 585),
        'E2': (100, 465), 'E12': (100, 285), 'E3': (1100, 465), 'E13': (1100, 285),
        'E6': (130, 165), 'E4': (350, 65), 'E5': (1070, 165), 'E7': (850, 65),
    }
    positions.update({('E', index): locations[name] for index, name in model.labels.items()})
    for first, second in model.edges['A']:
        a, b = first[:2], second[:2]
        x1, y1 = positions[a]
        x2, y2 = positions[b]
        core = a[0] == b[0] == 'S'
        drawing.add(Line(x1, y1, x2, y2, strokeColor=TEAL if core else BORDER,
                         strokeWidth=2.7 if core else 1.8))
        if core:
            for start, end, point in [(first, second, .23), (second, first, .23)]:
                sx, sy = positions[start[:2]]
                ex, ey = positions[end[:2]]
                label(drawing, sx + (ex-sx)*point, sy + (ey-sy)*point + 8, f'p{start[2]}', TEAL)
        else:
            es, sw = (first, second) if first[0] == 'E' else (second, first)
            ex, ey = positions[es[:2]]
            sx, sy = positions[sw[:2]]
            label(drawing, ex + (sx-ex)*.32, ey + (sy-ey)*.32 + 7, f'p{sw[2]}')
    for (kind, index), (x, y) in positions.items():
        node(drawing, x, y, model.label((kind, index)),
             f'SwitchA[{index}]' if kind == 'S' else f'ES[{index}]', kind == 'S')
    return drawing


def auto_topology(model):
    drawing = Drawing(1200, 710)
    text(drawing, 600, 680, 'AutoNetwork - plane A shown', 20, INK, 'DocSans-Bold')
    text(drawing, 600, 653, 'Plane B mirrors all connections and port indexes. Each end system attaches to both planes.', 13, MUTED)
    positions = {('S', 0): (600, 430), ('S', 1): (600, 300)}
    for switch, y in [(0, 580), (1, 135)]:
        systems = sorted(es for es, attached in model.attached.items() if attached == switch)
        spacing = min(100, 1080 / max(1, len(systems)-1))
        for order, es in enumerate(systems):
            positions[('E', es)] = (600 + (order-(len(systems)-1)/2)*spacing, y)
    for first, second in model.edges['A']:
        x1, y1 = positions[first[:2]]
        x2, y2 = positions[second[:2]]
        core = first[0] == second[0] == 'S'
        drawing.add(Line(x1, y1, x2, y2, strokeColor=TEAL if core else BORDER,
                         strokeWidth=3 if core else 1.5))
        if core:
            label(drawing, x1+27, (y1+y2)/2, f'p{first[2]} / p{second[2]}', TEAL)
        else:
            es, sw = (first, second) if first[0] == 'E' else (second, first)
            ex, ey = positions[es[:2]]
            sx, sy = positions[sw[:2]]
            label(drawing, ex+(sx-ex)*.22, ey+(sy-ey)*.22, f'p{sw[2]}')
    for (kind, index), (x, y) in positions.items():
        node(drawing, x, y, model.label((kind, index)),
             f'SwitchA[{index}]' if kind == 'S' else f'ESGroup[{index}]', kind == 'S')
    text(drawing, 600, 65, '23 end systems | 2 switches per plane | 24 bidirectional links per plane | 100 Mbit/s', 13, MUTED)
    return drawing


class Diagram(Flowable):
    def __init__(self, drawing, width, max_height):
        super().__init__()
        self.drawing = drawing
        self.scale = min(width / drawing.width, max_height / drawing.height)
        self.width, self.height = drawing.width*self.scale, drawing.height*self.scale
        self.hAlign = 'CENTER'

    def draw(self):
        self.canv.saveState()
        self.canv.scale(self.scale, self.scale)
        renderPDF.draw(self.drawing, self.canv, 0, 0)
        self.canv.restoreState()


def paragraph(message, size=9, color=MUTED, leading=None):
    return Paragraph(message, ParagraphStyle('body', fontName='DocSans', fontSize=size,
                     leading=leading or size*1.38, textColor=color, alignment=TA_LEFT))


def heading(message, size=21):
    return paragraph(message, size, INK, size*1.2)


def make_table(headers, rows, widths, font_size=8):
    data = [[paragraph(escape(str(cell)).replace('\n', '<br/>'), font_size, colors.white) for cell in headers]]
    data += [[paragraph(escape(str(cell)).replace('\n', '<br/>'), font_size, INK) for cell in row] for row in rows]
    table = Table(data, colWidths=widths, repeatRows=1, hAlign='LEFT')
    table.setStyle(TableStyle([
        ('BACKGROUND', (0, 0), (-1, 0), INK),
        ('ROWBACKGROUNDS', (0, 1), (-1, -1), [colors.white, PALE]),
        ('VALIGN', (0, 0), (-1, -1), 'MIDDLE'),
        ('LEFTPADDING', (0, 0), (-1, -1), 6), ('RIGHTPADDING', (0, 0), (-1, -1), 6),
        ('TOPPADDING', (0, 0), (-1, 0), 7), ('BOTTOMPADDING', (0, 0), (-1, 0), 7),
        ('TOPPADDING', (0, 1), (-1, -1), 3), ('BOTTOMPADDING', (0, 1), (-1, -1), 3),
        ('LINEBELOW', (0, 0), (-1, 0), .7, TEAL),
    ]))
    return table


def vl_rows(model):
    return [[hex(v.identifier), model.labels[v.source] + (f' / stream {v.stream}' if model.name == 'AutoNetwork' else ''),
             ', '.join(model.label(route[-1]) for route in v.routes), v.payload,
             compact(in_ms(v.bag)), arrival_text(v.offset).removeprefix('Periodic '), arrival_text(v.arrival),
             compact(rate_kbps(v.rho)), v.sigma] for v in model.vls]


def footer(canvas, doc):
    canvas.setStrokeColor(BORDER)
    canvas.line(36, 29, doc.pagesize[0]-36, 29)
    canvas.setFont('DocSans', 7)
    canvas.setFillColor(MUTED)
    canvas.drawString(36, 17, 'AFDX | Configuration reference | ' + date.today().strftime('%d %B %Y'))
    canvas.drawRightString(doc.pagesize[0]-36, 17, f'{doc.page}')


def write_outputs(model, docs):
    docs.mkdir(parents=True, exist_ok=True)
    drawing = topology(model)
    svg_path = docs/'topology.svg'
    renderSVG.drawToFile(drawing, str(svg_path))
    svg = svg_path.read_text().replace('<title>...</title>', f'<title>{model.name} topology</title>')
    svg = svg.replace('font-family: DocSans-Bold;', "font-family: 'DejaVu Sans', sans-serif; font-weight: bold;")
    svg = svg.replace('font-family: DocSans;', "font-family: 'DejaVu Sans', sans-serif;")
    svg_path.write_text(svg)
    with (docs/'virtual-link-description.csv').open('w', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(['VL ID', 'Source', 'Destinations', 'Payload bytes', 'BAG ms',
                         'Release offset ms', 'Offered interval ms', 'rho kbit/s', 'sigma bit',
                         'Source ES index', 'Destination ES indexes', 'Routes (one plane)', 'Source stream index'])
        for row, vl in zip(vl_rows(model), model.vls):
            writer.writerow(row + [vl.source, '; '.join(str(route[-1][1]) for route in vl.routes),
                                   ' | '.join(' > '.join(model.label(node) for node in route) for route in vl.routes), vl.stream])
    page_size = landscape(A3 if model.es_count > 2 else A4)
    page_width = page_size[0] - 72
    story = [paragraph('NETWORK / TOPOLOGY', 9, TEAL), Spacer(1, 7),
             heading({'basicTwoEndSystem': 'Basic two-end-system network', 'realisticNetwork': 'Realistic network',
                      'AutoNetwork': 'AutoNetwork - legacy configuration copy'}[model.name]),
             Spacer(1, 7), paragraph(
                 f'{model.es_count} end systems &nbsp; / &nbsp; {model.switch_count} switch{"es" if model.switch_count != 1 else ""} per plane '
                 f'({model.switch_count*2} physical switches) &nbsp; / &nbsp; '
                 f'{len(model.unique_vls)} configured virtual link{"s" if len(model.unique_vls) != 1 else ""} &nbsp; / &nbsp; '
                 f'{len(model.vls)} source streams &nbsp; / &nbsp; 100 Mbit/s links', 10), Spacer(1, 8)]
    story.append(Diagram(drawing, page_width, 530 if model.es_count > 2 else 195))
    story += [Spacer(1, 8), paragraph(
        'Port labels pN are zero-based switch ethPort[N] indexes. E labels identify the topology nodes; '
        f'{model.es_group}[N] is the actual NED module index. S1 corresponds to SwitchA[0] and its redundant peer SwitchB[0].', 8.3)]
    if model.es_count > 2:
        story += [Spacer(1, 7), paragraph(
            'Multicast branches are listed explicitly in the route catalogue. The diagram shows physical '
            'connectivity, not traffic direction: all drawn links are bidirectional.', 8.3), PageBreak()]
    else:
        story += [Spacer(1, 10)]
    story += [paragraph('TRAFFIC / VIRTUAL LINKS', 9, TEAL), Spacer(1, 6),
              heading('Configured message set', 17), Spacer(1, 9)]
    widths = ([60, 54, 92, 150, 65, 65, 180, 130, 120] if model.es_count > 2
              else [46, 52, 75, 58, 45, 48, 120, 76, 76])
    widths[-1] += page_width - sum(widths)
    if model.name == 'AutoNetwork':
        widths = [65, 125, 135, 85, 65, 100, 150, 130, page_width-855]
    rows = vl_rows(model)
    batch_size = 21 if model.name == 'AutoNetwork' else len(rows)
    for start in range(0, len(rows), batch_size):
        if start:
            story += [PageBreak(), heading('Configured message set - continued', 17), Spacer(1, 9)]
        story.append(make_table(['VL ID', 'Source / stream' if model.name == 'AutoNetwork' else 'Source',
                                 'Receivers', 'Payload\n(bytes)', 'BAG\n(ms)', 'Offset\n(ms)',
                                 'Offered interval\n(ms)', 'rho\n(kbit/s)', 'sigma\n(bit)'],
                                rows[start:start+batch_size], widths, 9.2 if model.es_count > 2 else 7.9))
    story += [Spacer(1, 9), paragraph(
        'Payload is messageSource.packetLength, excluding configured frame headers. '
        'BAG is the minimum regulator release interval, not an end-to-end delay bound. '
        'U(a, b) means a newly drawn uniform inter-arrival interval; Periodic means a fixed interval. '
        'Offsets and offered intervals use the source\'s local clock.', 8.1)]
    if model.es_count == 2:
        route = ' > '.join(model.label(node) for node in model.vls[0].routes[0])
        story += [Spacer(1, 7), paragraph(
            f'<b>Active route:</b> {route} on both planes. The 32 ms release offset is inherited from '
            'Source.startTime = interArrivalTime; it is not explicitly set in this INI. '
            'The 47-byte frame header yields 303 bytes before MAC preamble/SFD.', 8.1)]
        story += [Spacer(1, 6), paragraph(
            '<b>Inactive routing entry:</b> 0x2000 points toward E0, but no source stream generates it. '
            'It is therefore excluded from the configured-message table.', 8.1)]
    elif model.name == 'AutoNetwork':
        story += [Spacer(1, 7), paragraph(
            '41 source streams use 38 distinct VL IDs. E9 streams 0-3 all use 0x1900; they are shown separately '
            'to preserve their individual payloads and regulator settings. U(0, 5) offsets are random initial '
            'release times, not periodic jitter. Every source stops at local time 10 s. '
            'rho and sigma are the configured policing parameters; sigma is in bits. '
            'E19 has no message sources. Receivers and routes follow SW0.txt and SW1.txt.', 8.1)]
    else:
        story += [Spacer(1, 7), paragraph(
            'intuniform(a, b) draws an integer byte length from a through b inclusive. '
            'All offsets are explicitly configured as 0 ms. Frame header: 55 bytes. '
            'rho and sigma are copied from INI values; no end-to-end latency measurements or delay bounds '
            'are inferred from them.', 8.1)]
    if model.es_count > 2:
        route_batch = 12 if model.name == 'AutoNetwork' else 15
        for start in range(0, len(model.unique_vls), route_batch):
            story += [PageBreak(), paragraph('FORWARDING / ROUTE CATALOGUE', 9, TEAL), Spacer(1, 7),
                      heading(f'VL routes {start+1}-{min(start+route_batch, len(model.unique_vls))}', 19), Spacer(1, 8),
                      paragraph('Derived by following output-port mappings from each VL source. '
                                'Each line is one receiver branch; the same logical path exists on plane B.', 9),
                      Spacer(1, 10)]
            rows = []
            for vl in model.unique_vls[start:start+route_batch]:
                routes = '\n'.join(' > '.join(model.label(node) for node in route) for route in vl.routes)
                rows.append([hex(vl.identifier), routes])
            table = make_table(['VL ID', 'Source > switches > receiver (one branch per line)'], rows,
                               [68, page_width-68], 10)
            story += [table, Spacer(1, 10), paragraph(
                f'Authoritative inputs: {model.name}.ned, {model.name}.ini and '
                + ', '.join(sorted(path.name for path in model.table_files)) + '. '
                f'Use the {model.es_group}[N] subtitles on the topology '
                'to locate the corresponding NED end system.', 8.1)]
    pdf = docs/'network-description.pdf'
    SimpleDocTemplate(str(pdf), pagesize=page_size, leftMargin=36, rightMargin=36,
                      topMargin=30, bottomMargin=39, title=f'{model.name}: topology and virtual links',
                      author='AFDX model documentation').build(story, onFirstPage=footer, onLaterPages=footer)
    (docs/'README.md').write_text(
        f'# {model.name}: topology and virtual links\n\n'
        '- [Combined topology, VL table and routes (PDF)](network-description.pdf)\n'
        '- [Editable vector topology (SVG)](topology.svg)\n'
        '- [VL table with implementation indexes and routes (CSV)](virtual-link-description.csv)\n\n'
        f'Derived from `{model.name}.ned`, `{model.name}.ini` and the configured routing tables. '
        'The documentation describes configured traffic, not measured or guaranteed latency.\n\n'
        'Both redundancy planes are validated to have matching physical connections and route tables. '
        'Diagram E labels and NED ES indexes are shown separately to prevent naming confusion.\n\n'
        'Regenerate from the AFDX repository root with Python and `reportlab` installed:\n\n'
        f'```sh\npython3 scripts/generate_network_docs.py --network {model.name}\n```\n'
    )
    return pdf


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    names = ['basicTwoEndSystem', 'realisticNetwork', 'AutoNetwork']
    parser.add_argument('--network', choices=names, action='append')
    args = parser.parse_args()
    fonts = Path('/usr/share/fonts/truetype/dejavu')
    pdfmetrics.registerFont(TTFont('DocSans', str(fonts/'DejaVuSans.ttf')))
    pdfmetrics.registerFont(TTFont('DocSans-Bold', str(fonts/'DejaVuSans-Bold.ttf')))
    pdfmetrics.registerFontFamily('DocSans', normal='DocSans', bold='DocSans-Bold')
    for name in args.network or names:
        model = Model(NETWORKS/name)
        pdf = write_outputs(model, model.folder/'docs')
        print(f'{name}: {len(model.unique_vls)} VLs, {len(model.vls)} source streams, {model.es_count} end systems, '
              f'{model.switch_count} switches per plane -> {pdf}')


if __name__ == '__main__':
    main()
