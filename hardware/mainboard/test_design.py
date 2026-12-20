import unittest
from build import check, make_parts


class Connectivity(unittest.TestCase):
    def test_nets(self):
        check(make_parts())

    def test_reject_bad_assembly(self):
        for ref, pad, wrong in [('J1','B6','USB_N'), ('R3','2','VBUS'),
                                ('R2','2','USB_DP'), ('U9','44','USB_DM'), ('U9','30','+3V3'),
                                ('U9','46','LCD_D13'), ('U9','69','KEY2'), ('U1','5','+3V3'), ('J3','2','GND'),
                                ('R102','1','GND'), ('D18','B','LED2_B')]:
            with self.subTest(ref=ref, pad=pad):
                parts = make_parts()
                parts[ref]['pins'][pad]['net'] = wrong
                with self.assertRaises(AssertionError):
                    check(parts)

    def test_reject_rail_above_panel_limit(self):
        parts = make_parts()
        parts['R11']['value'] = '57.6k 0.1%'
        with self.assertRaises(AssertionError):
            check(parts)

    def test_usb_receptacle(self):
        for pad, wrong in [('A12B1','VBUS'), ('A1B12','VBUS'), ('A9B4','GND'), ('A4B9','GND'),
                           ('A5','CC2'), ('B5','CC1'), ('A8','USB_P'), ('B8','USB_N'),
                           ('MP1','GND')]:
            with self.subTest(pad=pad):
                parts = make_parts()
                parts['J1']['pins'][pad]['net'] = wrong
                with self.assertRaises(AssertionError):
                    check(parts)
        parts = make_parts()
        parts['J1']['pins']['S1'] = dict(name='SHIELD', net='GND')
        with self.assertRaises(AssertionError):
            check(parts)

    def test_cc_pull_downs(self):
        for key, value in [('value', '51k'), ('dnp', True)]:
            parts = make_parts()
            parts['R4'][key] = value
            with self.assertRaises(AssertionError):
                check(parts)

    def test_reject_unpopulated_light(self):
        parts = make_parts()
        parts['D14']['dnp'] = True
        with self.assertRaises(AssertionError):
            check(parts)
