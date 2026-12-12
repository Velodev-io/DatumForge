#!/usr/bin/env python3
"""Validate the builtin-2 hole and thread catalog and generate its C++ tables.

The JSON file is the single source of the catalog values. Without arguments the
script checks the tables for internal consistency (tap drill < major diameter <
close < normal < loose clearance, monotonic size progressions, heads that clear
their counterbores and countersinks, known sources) and that the generated
HoleCatalogData.inc is current. With --write it regenerates the .inc file.
"""
import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / 'src/features/hole-catalog-builtin-2.json'
OUTPUT = ROOT / 'src/features/HoleCatalogData.inc'
UNITS = {'mm': 1e-3, 'in': 0.0254}
FAMILIES = {'Simple', 'Counterbore', 'Countersink', 'Tapped', 'PipeTap'}
MINOR = 1.082532  # ISO 68-1 / ASME B1.1 basic profile: D1 = D - 1.082532 P


class CatalogError(Exception):
    pass


def require(condition, message):
    if not condition:
        raise CatalogError(message)


def pitch_text(pitch):
    text = f'{pitch:g}'
    return text if '.' in text else text + '.0'


def nominal(size):
    """Nominal alias of an inch fastener size: '1/4-20' -> '1/4', '#10-24' -> '#10'."""
    match = re.fullmatch(r'(#\d+|\d+/\d+|\d+)-\d+', size)
    return match.group(1) if match else ''


def thread_rows(name, table):
    unit = UNITS[table['unit']]
    rows = []
    for size, major, pitch_or_tpi, tap in table['rows']:
        if table['unit'] == 'mm':
            pitch = pitch_or_tpi
            designation = size if 'x' in size else f'{size}x{pitch_text(pitch)}'
            alias = ''
        else:
            pitch = 1.0 / pitch_or_tpi
            series = table['series']
            designation = size if series == 'NPT' else f'{size} {series}'
            npt = re.fullmatch(r'(.*)-[\d.]+ NPT', size)
            alias = f'{npt.group(1)} NPT' if npt else ''
        if table['series'] == 'NPT':
            # Taper pipe thread: h = 0.8 p (ASME B1.20.1), minor at the outside diameter.
            minor = major - 1.6 * pitch
        else:
            minor = major - MINOR * pitch
        rows.append({'size': size, 'alias': alias, 'designation': designation,
                     'major': major * unit, 'minor': minor * unit, 'pitch': pitch * unit,
                     'tap': tap * unit, 'raw': (major, pitch, tap), 'table': name})
    return rows


def validate(data):
    sources = data['sources']
    require(data['catalog'] == 'builtin-2', 'catalog id must be builtin-2')
    for key, source in sources.items():
        require(source.get('citation') and source.get('verification'), f'source {key} incomplete')

    def check_sources(kind, name, table):
        require(table.get('sources'), f'{kind} {name} has no source')
        for s in table['sources']:
            require(s in sources, f'{kind} {name} cites unknown source {s}')

    threads = {}
    for name, table in data['threads'].items():
        check_sources('thread table', name, table)
        rows = thread_rows(name, table)
        sizes = [r['size'] for r in rows]
        require(len(sizes) == len(set(sizes)), f'duplicate size in {name}')
        majors = [r['raw'][0] for r in rows]
        require(majors == sorted(majors), f'{name}: major diameters not ascending')
        for r in rows:
            major, pitch, tap = r['raw']
            require(0 < tap < major, f'{name} {r["size"]}: tap drill not below major diameter')
            if table['series'] == 'NPT':
                require(tap < major - 1.6 * pitch,
                        f'{name} {r["size"]}: pipe tap drill above the thread minor diameter')
            else:
                require(tap >= major - MINOR * pitch - 1e-9,
                        f'{name} {r["size"]}: tap drill below the basic minor diameter')
            if table['unit'] == 'mm':
                require(abs(tap - (major - pitch)) <= 0.06 + 1e-9,
                        f'{name} {r["size"]}: tap drill not within 0.06 mm of D - P')
        if len(set(majors)) == len(majors):
            taps = [r['raw'][2] for r in rows]
            require(all(a < b for a, b in zip(taps, taps[1:])), f'{name}: tap drills not ascending')
        threads[name] = rows

    clearances = {}
    for name, table in data['clearance'].items():
        check_sources('clearance table', name, table)
        columns = len(table['columns']) - 2
        require(columns in (2, 3), f'{name}: clearance tables have two or three fits')
        sizes = [row[0] for row in table['rows']]
        require(len(sizes) == len(set(sizes)), f'duplicate size in {name}')
        previous = None
        for row in table['rows']:
            require(len(row) == columns + 2, f'{name} {row[0]}: wrong column count')
            major, fits = row[1], row[2:]
            require(major < fits[0], f'{name} {row[0]}: closest clearance not above major')
            require(all(a < b for a, b in zip(fits, fits[1:])),
                    f'{name} {row[0]}: clearance fits not close < normal < loose')
            if previous:
                require(all(a < b for a, b in zip(previous, [major, *fits])),
                        f'{name} {row[0]}: clearance progression not monotonic')
            previous = [major, *fits]
        clearances[name] = table

    heads = {}
    for name, table in data['heads'].items():
        check_sources('head table', name, table)
        sizes = [row[0] for row in table['rows']]
        require(len(sizes) == len(set(sizes)), f'duplicate size in {name}')
        diameters = [row[1] for row in table['rows']]
        require(all(a < b for a, b in zip(diameters, diameters[1:])),
                f'{name}: head diameters not ascending')
        if 'counterbore' in table['columns']:
            bores = [row[3] for row in table['rows']]
            heights = [row[2] for row in table['rows']]
            require(all(a <= b for a, b in zip(bores, bores[1:])),
                    f'{name}: counterbores not ascending')
            require(all(0 < a < b for a, b in zip(heights, heights[1:])),
                    f'{name}: head heights not ascending')
            for row in table['rows']:
                require(row[3] > row[1], f'{name} {row[0]}: counterbore does not clear the head')
        heads[name] = table

    seen = set()
    for entry in data['standards']:
        family = entry['family']
        require(family in FAMILIES, f'{entry["standard"]}: unknown family {family}')
        require(entry['types'], f'{entry["standard"]}: no types')
        for t in entry['types']:
            key = (entry['dataset'], entry['standard'], t)
            require(key not in seen, f'duplicate standard entry {key}')
            seen.add(key)
        if family in ('Tapped', 'PipeTap'):
            require(entry.get('threads') and all(t in threads for t in entry['threads']),
                    f'{entry["standard"]}: tapped standards need thread tables')
            names = [r['size'] for t in entry['threads'] for r in threads[t]]
            require(len(names) == len(set(names)), f'{entry["standard"]}: duplicate thread size')
            continue
        clearance = clearances.get(entry.get('clearance'))
        require(clearance, f'{entry["standard"]}: unknown clearance table')
        require(len(entry['fits']) == len(clearance['columns']) - 2,
                f'{entry["standard"]}: fit names do not match the clearance columns')
        if family in ('Counterbore', 'Countersink'):
            require(entry.get('head') in heads, f'{entry["standard"]}: needs a head table')
        if family == 'Countersink':
            require(0 < entry.get('angle', 0) < 180, f'{entry["standard"]}: countersink angle')
        if entry.get('head'):
            head = heads[entry['head']]
            rows = {row[0]: row for row in clearance['rows']}
            for hrow in head['rows']:
                require(hrow[0] in rows, f'{entry["head"]} {hrow[0]} not in {entry["clearance"]}')
                widest = rows[hrow[0]][-1]
                if family == 'Counterbore':
                    require(hrow[3] > widest, f'{entry["standard"]} {hrow[0]}: counterbore '
                            'not above the loosest clearance')
                if family == 'Countersink':
                    require(hrow[1] > widest, f'{entry["standard"]} {hrow[0]}: countersink '
                            'not above the loosest clearance')
    for selection in data['thread_selections']:
        require(all(t in threads for t in selection['threads']), 'unknown thread selection table')
    require(data.get('omitted') and data.get('equivalences'), 'omitted/equivalences must be recorded')
    return threads


def number(value):
    return format(value, '.12g')


def text(value):
    return 'nullptr' if value is None else json.dumps(value)


def generate(data, threads):
    out = ['// Generated by tools/hole_catalog.py from src/features/hole-catalog-builtin-2.json.',
           '// Do not edit: change the JSON and run tools/hole_catalog.py --write.',
           f'constexpr char kCatalogId[] = {text(data["catalog"])};', '']

    def joined(names):
        return '; '.join(names)

    for name, rows in threads.items():
        out.append(f'constexpr ThreadRowData kThread_{name}[] = {{')
        for r in rows:
            out.append(f'    {{{text(r["size"])}, {text(r["alias"])}, {text(r["designation"])}, '
                       f'{number(r["major"])}, {number(r["minor"])}, {number(r["pitch"])}, '
                       f'{number(r["tap"])}}},')
        out.append('};')
    out.append('constexpr ThreadTableData kThreadTables[] = {')
    for name, rows in threads.items():
        table = data['threads'][name]
        out.append(f'    {{{text(name)}, {text(joined(table["sources"]))}, kThread_{name}, '
                   f'{len(rows)}}},')
    out += ['};', '']

    for name, table in data['clearance'].items():
        unit = UNITS[table['unit']]
        out.append(f'constexpr ClearanceRowData kClearance_{name}[] = {{')
        for row in table['rows']:
            fits = [*row[2:], 0.0, 0.0][:3]
            out.append(f'    {{{text(row[0])}, {text(nominal(row[0]))}, {number(row[1] * unit)}, '
                       f'{{{", ".join(number(f * unit) for f in fits)}}}}},')
        out.append('};')
    out.append('constexpr ClearanceTableData kClearanceTables[] = {')
    for name, table in data['clearance'].items():
        out.append(f'    {{{text(name)}, {text(joined(table["sources"]))}, kClearance_{name}, '
                   f'{len(table["rows"])}}},')
    out += ['};', '']

    for name, table in data['heads'].items():
        unit = UNITS[table['unit']]
        out.append(f'constexpr HeadRowData kHead_{name}[] = {{')
        for row in table['rows']:
            values = [*row[1:], 0.0, 0.0][:3]
            out.append(f'    {{{text(row[0])}, {", ".join(number(v * unit) for v in values)}}},')
        out.append('};')
    out.append('constexpr HeadTableData kHeadTables[] = {')
    for name, table in data['heads'].items():
        out.append(f'    {{{text(name)}, {text(joined(table["sources"]))}, kHead_{name}, '
                   f'{len(table["rows"])}}},')
    out += ['};', '']

    out.append('constexpr StandardData kStandards[] = {')
    for e in data['standards']:
        types = [*e['types'], None][:2]
        fits = [*e.get('fits', ['Normal']), None, None][:3]
        tables = [*e.get('threads', []), None, None][:2]
        out.append(f'    {{{text(e["dataset"])}, {text(e["standard"])}, '
                   f'{{{", ".join(text(t) for t in types)}}}, {text(e["family"])}, '
                   f'{text(e.get("clearance"))}, {text(e.get("head"))}, '
                   f'{{{", ".join(text(f) for f in fits)}}}, '
                   f'{{{", ".join(text(t) for t in tables)}}}, {number(e.get("angle", 0))}}},')
    out += ['};', '']

    out.append('constexpr ThreadSelectionData kThreadSelections[] = {')
    for s in data['thread_selections']:
        tables = [*s['threads'], None][:2]
        out.append(f'    {{{text(s["standard"])}, {text(s["type"])}, '
                   f'{{{", ".join(text(t) for t in tables)}}}}},')
    out.append('};')
    return '\n'.join(out) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--write', action='store_true', help='regenerate HoleCatalogData.inc')
    parser.add_argument('--data', type=Path, default=DATA, help='catalog JSON (falsification runs)')
    args = parser.parse_args()
    data = json.loads(args.data.read_text())
    try:
        threads = validate(data)
    except CatalogError as error:
        print(f'Fail: {error}')
        return 1
    generated = generate(data, threads)
    if args.write:
        OUTPUT.write_text(generated)
        print(f'Wrote {OUTPUT.relative_to(ROOT)}')
    elif args.data == DATA and (not OUTPUT.is_file() or OUTPUT.read_text() != generated):
        print('Fail: HoleCatalogData.inc is stale; run tools/hole_catalog.py --write')
        return 1
    counts = {name: len(rows) for name, rows in threads.items()}
    print(f'Pass: builtin-2 catalog consistent ({len(data["standards"])} standard entries, '
          f'thread rows {counts}, {len(data["sources"])} sources)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
