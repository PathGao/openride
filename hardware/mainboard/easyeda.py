"""Offline EasyEDA Pro review export. Exit 1 on mismatch, 2 on unresolved full ERC."""
import csv
import json
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parents[1] / '.toolchain'
SCRIPTS = TOOLS / 'easyeda-skill/scripts'
CONVERTER = TOOLS / 'kicad-to-easyeda/scripts/convert-kicad.js'


def intent():
    pins, parts = {}, {}
    with (HERE / 'connections.csv').open(newline='', encoding='utf-8') as file:
        for row in csv.DictReader(file):
            ref, pad, net = row['ref'], row['pad_or_logical_port'], row['net']
            if not ref or not pad or (ref, pad) in pins:
                raise ValueError(f'Invalid or duplicate CSV pin: {ref}.{pad}')
            pins[ref, pad] = net
            parts.setdefault(ref, {'id': ref, 'symbol': 'OR3:' + ref, 'pins': {}})['pins'][pad] = net or 'NC'
    return pins, {'parts': list(parts.values())}


def markers(project):
    # The converter emits two non-electrical diagonal lines per KiCad NC.
    # Native noConnected state requires an open client document (skill docs/cli.md).
    sheet, = (project / 'sch').glob('*/*.esch2')
    on_page = False
    strokes = Counter()
    with sheet.open(encoding='utf-8') as records:
        for record in records:
            header, data = record.rstrip().removesuffix('|').split('||', 1)
            kind = json.loads(header)['type']
            if kind == 'DOCHEAD':
                on_page = json.loads(data)['docType'] == 'SCH_PAGE'
            if on_page and kind == 'LINE':
                line = json.loads(data)
                x, y = line['startX'], line['startY']
                dx, dy = line['endX'] - x, line['endY'] - y
                if abs(dx) > 0.001 and abs(abs(dx) - abs(dy)) < 0.001:
                    strokes[round(x + dx/2, 4), round(y + dy/2, 4), dx*dy > 0] += 1
    return strokes


def verify(project, sheet, expected):
    actual = {}
    for net in sheet['nets'] + [dict(name='', pins=sheet['unconnected'])]:
        for pin in net['pins']:
            key = pin['ref'], pin['num']
            if key in actual:
                raise ValueError(f'Duplicate exported pin: {key}')
            actual[key] = net['name']
    if actual != expected:
        raise ValueError(f'Expected only: {expected.items()-actual.items()}\n'
                         f'Export only: {actual.items()-expected.items()}')
    strokes = markers(project)
    for pin in sheet['unconnected']:
        for slope in (False, True):
            if strokes[round(pin['x'], 4), round(pin['y'], 4), slope] != 1:
                raise ValueError(f'NC cross missing or duplicated: {pin}')
    print(f"{len(actual)} pins match, {len(sheet['nets'])} nets, "
          f"{len(sheet['unconnected'])} open pins with graphic NC crosses only.")


def main():
    out = Path(tempfile.mkdtemp(dir=TOOLS, prefix='easycheck-'))
    project = out / 'project'
    print(f'Review output: {out}', flush=True)
    subprocess.run(['node', CONVERTER, 'convert', HERE, project, '--project-name', 'OpenRide'],
                   cwd=out, check=True)
    expected, design = intent()
    spec = out / 'intent.json'
    spec.write_text(json.dumps(design, indent=2) + '\n', encoding='utf-8')

    def report(tool, name, *options):
        # Node may exit before a large JSON report drains through a pipe.
        with (out / name).open('wb') as stream:
            result = subprocess.run(['node', SCRIPTS / tool, '--dir', project, '--json', *options],
                                    cwd=out, stdout=stream)
        if result.returncode and (tool != 'erc.js' or result.returncode != 1):
            result.check_returncode()
        data = json.loads((out / name).read_bytes())
        if tool == 'erc.js':
            if result.returncode != int(bool(data['errors'])):
                raise RuntimeError(f'Inconsistent ERC status: {name}')
            print(name, {key: dict(Counter(r['id'] for r in data[key])) for key in ('errors','warnings')})
        return data

    sheet, = report('netlist.js', 'nets.json')
    full = report('erc.js', 'full-erc.json')
    schematic = report('erc.js', 'schematic-erc.json', '--design', spec, '--no-pcb')
    verify(project, sheet, expected)
    if schematic['errors']:
        return 1
    if full['errors']:
        print('Full ERC failed. See full-erc.json. Not for production.')
        return 2
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
