"""OpenRide v3 engineering netlist. All pad keys are physical pin numbers."""
import json
from display import add_display
from pathlib import Path

HERE = Path(__file__).resolve().parent
MECH = json.loads((HERE / 'mechanical.json').read_text())
# ESP32-S31 datasheet v0.6, table 2-1 and appendix A. Columns start at pad 1.
PADS = """
ANT VDDA3 VDDA4 CHIP_PU XTAL_32K_N/GPIO0 XTAL_32K_P/GPIO1 GPIO2 GPIO3 GPIO4 GPIO5
VDDPST_1 GPIO6 GPIO7 GPIO8 GPIO9 GPIO10 GPIO11 VREF_TOUCH GPIO12 GPIO13
GPIO14 GPIO15 GPIO16 GPIO17 GPIO18 GPIO19 SDIO_DATA0 SDIO_DATA1 SDIO_DATA2 VDD_PSRAM_1P8_1
SDIO_DATA3 SDIO_CLK SDIO_CMD VDD_PSRAM_1P8_2 VDD_LDO_1P8 SPICS SPIQ SPIWP VDD_SPI SPIHD
SPICLK SPID VCCA/VDDPST_2 USB_DP USB_DM GPIO33 GPIO34 GPIO35 GPIO36 GPIO37
GPIO38 GPIO39 GPIO40 VDDPST_3 GPIO42 GPIO43 GPIO44 GPIO45 GPIO46 GPIO47
GPIO48 GPIO49 VREF_ADC VDDPST_4 GPIO50 GPIO51 GPIO52 GPIO53 MTDO MTCK
MTDI MTMS GPIO58 GPIO59 GPIO60 GPIO61 VDDA1 XTAL_N XTAL_P VDDA2 GND
""".split()
NETS = """
RF_IN +3V3 +3V3 CHIP_PU I2C_SDA I2C_SCL GNSS_RXD GNSS_TXD AUD_P AUD_N
+3V3 GNSS_PPS IMU_INT1 LCD_D0 LCD_D1 LCD_D2 LCD_D3 - LCD_D4 LCD_D5
LCD_D6 LCD_D7 LCD_D8 LCD_D9 LCD_D10 LCD_D11 SD_D0 SD_D1 SD_D2 PSRAM_1V8
SD_D3 SD_CLK SD_CMD PSRAM_1V8 PSRAM_1V8 SPICS SPIQ SPIWP VDD_SPI SPIHD
SPICLK SPID +3V3 USB_DP USB_DM KEY2 KEY3 LCD_D14 LCD_D15 -
LCD_SCK LCD_SDI LCD_PCLK +3V3 LCD_CS LCD_DE LCD_HS LCD_VS ANT_TXD ANT_RXD
ANT_CTS ANT_RTS - +3V3 PWR_KEY BL_PWM SYS_INT TP_INT LCD_D12 LCD_D13
KEY4 ANT_PWR_EN DBG_TX DBG_RX STRAP60 BOOT +3V3 XTAL_N XTAL_P +3V3 GND
""".split()


def make_parts():
    parts = {}
    for group, components in json.loads((HERE / 'peripherals.json').read_text()).items():
        for ref, part in components.items():
            pins = {pad: dict(name=name, net=net) for pad, name, net in part['pins']}
            assert ref not in parts and len(pins) == len(part['pins']), ref
            parts[ref] = dict(group=group, value=part['value'], dnp=part.get('dnp', False), pins=pins)

    def add(ref, value, nets, names=None, group='s31', dnp=False):
        if isinstance(nets, str):
            nets = nets.split()
        if not names:
            names = ['~'] * len(nets)
        assert len(nets) == len(names) and ref not in parts
        parts[ref] = dict(group=group, value=value, dnp=dnp, pins={
            str(i): dict(name=name, net=None if net == '-' else net)
            for i, (name, net) in enumerate(zip(names, nets), 1)})
    add('U9', 'ESP32-S31NRV16', NETS, PADS)
    add('U23', 'W25Q128JVSIQ',
        'SPICS SPIQ SPIWP GND SPID SPICLK SPIHD VDD_SPI',
        'CS# DO WP# GND DI CLK HOLD# VCC'.split())
    add('R101', '10k', '+3V3 CHIP_PU')
    add('C101', '1uF', 'CHIP_PU GND')
    add('R102', '10k / strap 3.3V', '+3V3 LCD_D15')
    add('R103', '10k', '+3V3 BOOT')
    add('R104', '10k', '+3V3 STRAP60')
    add('R105', '499R', 'DBG_TX UART0_TX')
    for i, net in enumerate('CHIP_PU BOOT UART0_TX DBG_RX GND +3V3'.split()):
        add(f'TP{60+i}', net, net)
    add('L5', '24nH 0201', 'XTAL_P XOUT')
    add('Y2', '40MHz / CL TBD', 'XOUT GND XTAL_N GND')
    add('C102', 'CL TBD', 'XOUT GND')
    add('C103', 'CL TBD', 'XTAL_N GND')
    i = 104
    for pad in (11, 43, 54, 64, 30, 34, 39, 77, 80, 2, 3):
        for value in {77:['10nF','1uF'],80:['10nF','1uF'],2:['10uF','1uF'],
                      3:['1uF']}.get(pad, ['100nF','1uF'] if pad in (30,34,39) else ['100nF']):
            add(f'C{i}', f'{value} @U9.{pad}', [NETS[pad-1], 'GND'])
            i += 1
    add('C125', '100nF @U23', 'VDD_SPI GND')
    add('C126', '1uF @U23', 'VDD_SPI GND')
    add('C127', '10uF @entry', '+3V3 GND')
    add('R106', '100k', 'LCD_EN GND')
    add('R107', '100k', 'BL_PWM GND')
    add('R108', '100k', 'LCD_RST GND')
    add_display(add)
    add('X5', 'RF matching + antenna / LOGICAL ONLY', 'RF_IN GND', ['RF_IN','GND'], group='ports')
    return parts
