import unittest

from design import make_parts
from display import check_display


class Display(unittest.TestCase):
    def test_panel(self):
        parts = make_parts()
        check_display(parts)
        for ref, names in [
            ('J20', 'LEDK LEDA GND VCI DR0 DR1 DR2 DR3 DR4 DR5 DR6 DR7 '
                    'DG0 DG1 DG2 DG3 DG4 DG5 DG6 DG7 DB0 DB1 DB2 DB3 DB4 DB5 DB6 DB7 '
                    'GND PCLK NC HSD VSD DEN NC GND RESX SPI_CS SPI_SCL SPI_SDA'),
            ('J21', 'RTN INT SDA SCL GND VDD'),
        ]:
            pins = parts[ref]['pins']
            self.assertEqual([pins[str(i+1)]['name'] for i in range(len(pins))], names.split())

    def test_reject_miswiring(self):
        for ref, pin, net in [('J20', '31', 'GND'), ('J21', '1', 'TP_RST'),
                              ('TP81', '1', 'TP_RTN'), ('R200', '2', 'TFT_DB2'),
                              ('U33', '5', '+3V3'), ('D30', '1', 'BL_SW'),
                              ('R233', '1', 'BL_ANODE'), ('U32', '4', 'I2C_SCL')]:
            with self.subTest(ref=ref, pin=pin):
                parts = make_parts()
                parts[ref]['pins'][pin]['net'] = net
                with self.assertRaises(AssertionError):
                    check_display(parts)

    def test_reject_excess_current(self):
        parts = make_parts()
        parts['R233']['value'] = '2.2R 1%'
        with self.assertRaises(AssertionError):
            check_display(parts)
