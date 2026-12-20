"""Expand design pins into one review line per reference, never a placement file."""
import argparse
import csv
import io
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent
CONNECTIONS = ROOT.parent / 'mainboard/connections.csv'
OUTPUT = ROOT / 'board-bom.csv'
# The other budget rows cover kits, off-board assemblies or the bare PCB.
DIRECT = '01 02a 04 05b 05c 06 07 08 09a 09b 10a 10b 10c 10d 10e 12a 12b 13a 14a 14b 14c 14d 15a'.split()


def read(path):
    with path.open(encoding='utf-8-sig', newline='') as f:
        return list(csv.DictReader(f))


def index(path, key):
    rows = read(path)
    by_key = {r[key]: r for r in rows}
    if len(rows) != len(by_key):
        raise ValueError(f'{path}: duplicate {key}')
    return by_key


def expand(pins):
    parts = index(ROOT / 'parts.csv', 'id')
    choices = index(ROOT / 'selection.csv', 'value')
    rows, seen = {}, set()
    for pin in pins:
        ref, value, dnp = pin['ref'], pin['value'], pin['dnp']
        key = ref, pin['pad_or_logical_port']
        if not all(key) or key in seen or dnp not in ('0', '1'):
            raise ValueError(f'invalid or duplicate pin: {key}')
        seen.add(key)
        identity = dict(ref=ref, group=pin['group'], value=value, dnp=dnp)
        if ref in rows:
            if any(rows[ref][k] != v for k, v in identity.items()):
                raise ValueError(f'inconsistent pins: {ref}')
            rows[ref]['pins'] += 1
            continue
        kind = '装配'
        if value.endswith('/ LOGICAL ONLY'):
            kind = '逻辑口'
        elif ref.startswith('TP') or value in ('NetTie', '扬声器弹片触点'):
            kind = '板上铜箔'
        elif dnp == '1':
            kind = 'DNP'
        name = value.partition(' @')[0]
        if name.startswith(('0R / ', '0R 待调', '10k / ')):
            name = name.split()[0]
        choice = choices.get(name, {}) if kind in ('DNP', '装配') else {}
        bid = choice.get('budget_id', '')
        budget = parts[bid] if bid else {}
        source = choice.get('source') or budget.get('source', '')
        if source.startswith('C') and source[1:].isdigit():
            source = f'https://www.lcsc.com/product-detail/{source}.html'
        price = '不计'
        if kind == '装配':
            price = '参考价' if budget.get('tiers') else ('待询价' if bid in DIRECT else '组内待核' if bid else '未归组')
        rows[ref] = dict(**identity, pins=1, kind=kind, qty=int(kind == '装配'),
                         budget_id=bid, candidate_mpn=choice.get('mpn', ''),
                         package=choice.get('package', '') or ('待核' if kind in ('DNP', '装配') else ''),
                         price_status=price, source=source)
    return list(rows.values())


def audit(rows):
    counts = Counter(r['budget_id'] for r in rows if r['qty'])
    parts = index(ROOT / 'parts.csv', 'id')
    errors = [f"{k}: board={counts[k]} budget={parts[k]['qty']}"
              for k in DIRECT if counts[k] != int(parts[k]['qty'])]
    if counts['']:
        errors.append('未归组: ' + ' '.join(r['ref'] for r in rows if r['price_status'] == '未归组'))
    return errors


def render(rows):
    buf = io.StringIO()
    writer = csv.DictWriter(buf, fieldnames=rows[0], lineterminator='\n')
    writer.writeheader()
    writer.writerows(rows)
    return buf.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    rows = expand(read(CONNECTIONS))
    data = render(rows).encode()
    errors = audit(rows)
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_bytes() != data:
            errors.append('请重新运行 board_bom.py 生成明细')
    else:
        OUTPUT.write_bytes(data)
    print(len(rows), '位号', dict(Counter(r['kind'] for r in rows)),
          '待选', [r['ref'] for r in rows if r['qty'] and not r['candidate_mpn']])
    if errors:
        raise SystemExit('\n'.join(errors))


if __name__ == '__main__':
    main()
