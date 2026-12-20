import unittest

from board_bom import CONNECTIONS, OUTPUT, audit, expand, read, render


class BoardBomTest(unittest.TestCase):
    def test_every_pin_counted_once(self):
        pins = read(CONNECTIONS)
        rows = expand(pins)
        self.assertEqual(sum(r['pins'] for r in rows), len(pins))
        self.assertEqual(len(rows), len({p['ref'] for p in pins}))
        self.assertFalse(audit(rows))
        self.assertEqual(render(rows).encode(), OUTPUT.read_bytes())

    def test_missing_direct_component_is_reported(self):
        rows = expand([p for p in read(CONNECTIONS) if p['ref'] != 'U9'])
        self.assertIn('01: board=0 budget=1', audit(rows))

    def test_duplicate_or_inconsistent_pins(self):
        pin = read(CONNECTIONS)[0]
        for other in [pin, dict(pin, value='?', pad_or_logical_port='other')]:
            with self.assertRaises(ValueError):
                expand([pin, other])

    def test_unknown_parts_count_but_do_not_gain_prices(self):
        base = read(CONNECTIONS)[0]
        rows = expand([dict(base, ref='J90', value='new'),
                       dict(base, ref='J91', value='new', dnp='1'),
                       dict(base, ref='X90', value='new / LOGICAL ONLY'),
                       dict(base, ref='TP90', value='new')])
        self.assertEqual([r['qty'] for r in rows], [1, 0, 0, 0])
        self.assertIn('未归组: J90', audit(rows))
        self.assertEqual(rows[0]['candidate_mpn'], '')
