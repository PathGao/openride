"""Candidate TFT-H035A24WVIST6C40 V0-3 connections. FPC contact side still TBD."""
import csv
from pathlib import Path


def add_display(add):
    def part(ref, value, nets, names=''):
        add(ref, value, nets, names.split(), group='display')

    with Path(__file__).with_name('panel.csv').open(newline='') as source:
        rows = list(csv.DictReader(source))

    def connector(ref, kind, nets):
        pins = [row for row in rows if row['connector'] == kind]
        assert [int(row['pin']) for row in pins] == list(range(1, len(nets) + 1))
        assert all(row['pitch_mm'] == '0.5' for row in pins)
        add(ref, f'{kind} {len(nets)}P 0.5mm TBD', nets,
            [row['signal'] for row in pins], group='display')

    # RGB565 high bits on RGB888 bus. Confirm ST7701S mode, init and LSB
    # straps with module vendor. Tune series R at source after SI measurement.
    colors = [f'TFT_D{c}{i}' for c in 'RGB' for i in range(8)]
    connector('J20', 'TFT', ['BL_FB', 'BL_ANODE', 'GND', 'VCI'] + colors +
              'GND TFT_PCLK - TFT_HS TFT_VS TFT_DE - GND TFT_RST TFT_CS TFT_SCK TFT_SDI'.split())
    rgb = colors[19:] + colors[10:16] + colors[3:8]
    for i, net in enumerate(rgb):
        part(f'R{200+i}', '22R', ['D15_BUF' if i == 15 else f'LCD_D{i}', net])
    for i, signal in enumerate('PCLK HS VS DE RST CS SCK SDI'.split()):
        part(f'R{216+i}', '22R', f'LCD_{signal} TFT_{signal}')
    for i, net in enumerate(colors[:3] + colors[8:10] + colors[16:19]):
        part(f'R{224+i}', '0R / LSB TBD', [net, 'GND'])
    part('R232', '10k', 'VCI TFT_CS')

    # TI SLVSEN5B p3. Verify VCI tolerance including +3V3 error and switch drop.
    part('U30', 'TPS22919DCKR', '+3V3 GND LCD_EN - VCI VCI', 'IN GND ON NC QOD OUT')
    part('C200', '1uF', '+3V3 GND')
    part('C201', '4.7uF', 'VCI GND')
    part('C202', '100nF @J20', 'VCI GND')
    # TI SCES223U p3. Isolate R102 strap when VCI is off. Check D15 skew.
    # Keep all other LCD outputs low/Hi-Z until VCI is valid and before shutdown.
    part('U33', 'SN74LVC1G125DBVR', 'GND LCD_D15 GND D15_BUF VCI', 'OE_N A GND Y VCC')
    part('C203', '100nF @U33', 'VCI GND')

    # TI SLVS790E pp3-5,11-12 DBV (not DRV). VSYS >= 3V, CTRL 5-100kHz.
    # Check C205 under bias and SW overshoot at open load (OVP up to 39V).
    # Limit accidental EasyScale ACK contention to <500uA. Use 20kHz PWM
    # so low pulses stay below 160us during mode selection (9.2.1.2).
    part('R235', '7.5k 1%', 'BL_PWM BL_CTRL')
    part('U31', 'TPS61165DBVR', 'VSYS BL_CTRL BL_SW GND BL_COMP BL_FB',
         'VIN CTRL SW GND COMP FB')
    part('L30', '10uH Isat>=1.6A', 'VSYS BL_SW')
    part('D30', 'B160 60V 1A', 'BL_ANODE BL_SW', 'K A')
    part('C204', '4.7uF 10V', 'VSYS GND')
    part('C205', '2.2uF 50V', 'BL_ANODE GND')
    part('C206', '220nF', 'BL_COMP GND')
    # 200mV nominal, 204mV / (2.7R * 0.99) = 76.32mA worst DC before drift.
    part('R233', '2.7R 1%', 'BL_FB GND')

    # V0-3 identifies CTP pin 1 only as RTN. Do not drive it as reset.
    connector('J21', 'CTP', 'TP_RTN TP_INT I2C_SDA I2C_SCL GND +3V3'.split())
    part('TP80', 'RTN TBD', 'TP_RTN')
    part('TP81', 'RESET spare', 'TP_RST')
    part('R234', '10k / INT TBD', '+3V3 TP_INT')
    part('C207', '1uF @J21', '+3V3 GND')
    part('C208', '100nF @J21', '+3V3 GND')
    # Vishay 84286 pp1-6, top view. Check optical bleed and CTP address.
    part('U32', 'VEML7700-TT', 'I2C_SCL +3V3 GND I2C_SDA', 'SCL VDD GND SDA')
    part('C209', '100nF @U32', '+3V3 GND')


def check_display(parts):
    def nets(ref):
        assert not parts[ref]['dnp'], ref
        pins = parts[ref]['pins']
        return [pins[str(i + 1)]['net'] for i in range(len(pins))]

    tft = nets('J20')
    assert len(tft) == 40 and tft[:4] == ['BL_FB', 'BL_ANODE', 'GND', 'VCI']
    assert tft[28:] == ['GND', 'TFT_PCLK', None, 'TFT_HS', 'TFT_VS', 'TFT_DE',
                        None, 'GND', 'TFT_RST', 'TFT_CS', 'TFT_SCK', 'TFT_SDI']
    assert nets('U33') == ['GND', 'LCD_D15', 'GND', 'D15_BUF', 'VCI']
    assert len(set(tft[4:28])) == 24
    for i, pad in enumerate([24,25,26,27,28,15,16,17,18,19,20,8,9,10,11,12]):
        source = 'D15_BUF' if i == 15 else f'LCD_D{i}'
        assert nets(f'R{200+i}') == [source, tft[pad-1]], pad
    for i, pad in enumerate([5,6,7,13,14,21,22,23]):
        assert nets(f'R{224+i}') == [tft[pad-1], 'GND'], pad
    for i, pad in enumerate([30,32,33,34,37,38,39,40]):
        assert nets(f'R{216+i}') == [tft[pad-1].replace('TFT_', 'LCD_'), tft[pad-1]], pad
    assert nets('U30') == ['+3V3', 'GND', 'LCD_EN', None, 'VCI', 'VCI']
    assert nets('R235') == ['BL_PWM', 'BL_CTRL']
    assert nets('U31') == ['VSYS', 'BL_CTRL', 'BL_SW', 'GND', 'BL_COMP', 'BL_FB']
    assert nets('L30') == ['VSYS', 'BL_SW'] and nets('D30') == ['BL_ANODE', 'BL_SW']
    assert nets('C205') == ['BL_ANODE', 'GND'] and nets('C206') == ['BL_COMP', 'GND']
    assert nets('R233') == ['BL_FB', 'GND'] and parts['R233']['value'] == '2.7R 1%'
    assert nets('U32') == ['I2C_SCL', '+3V3', 'GND', 'I2C_SDA']
    assert nets('J21') == ['TP_RTN', 'TP_INT', 'I2C_SDA', 'I2C_SCL', 'GND', '+3V3']
    assert {(ref, pad) for ref, part in parts.items() for pad, pin in part['pins'].items()
            if pin['net'] == 'TP_RTN'} == {('J21', '1'), ('TP80', '1')}
