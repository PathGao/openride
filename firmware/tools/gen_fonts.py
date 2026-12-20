"""Regenerate the UI fonts in firmware/ui/fonts/ (ui.md §14). Re-runnable; run after editing text.def or fields.def.

  python -I firmware/tools/gen_fonts.py

Needs (see FIRMWARE §16 tool table): node, lv_font_conv 1.5.3 under .toolchain/host/lv_font_conv,
NotoSansSC-Medium.otf and RobotoCondensed-Bold.ttf under .toolchain/host/fonts (both SIL OFL 1.1), with their
licence files LICENSE-noto-cjk.txt and LICENSE-roboto.txt.
Three sets: 240x320 (1x), 320x480 (4/3x), 480x800 (2x). The full table is GB2312 level 1+2 (6763 hanzi) as a stand-in for the 8105-character
通用规范汉字表, which has no machine-readable official list in the toolchain yet.
"""
import os, re, shutil, subprocess, sys

FW = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TC = os.environ.get('OPENRIDE_TOOLCHAIN') or os.path.join(FW, '..', '.toolchain')   # env.sh exports it
CONV = os.path.join(TC, 'host', 'lv_font_conv', 'node_modules', 'lv_font_conv', 'lv_font_conv.js')
CN = os.path.join(TC, 'host', 'fonts', 'NotoSansSC-Medium.otf')
LAT = os.path.join(TC, 'host', 'fonts', 'RobotoCondensed-Bold.ttf')
OUT = os.path.join(FW, 'ui', 'fonts')

ASCII = ''.join(chr(c) for c in range(0x20, 0x7F))
EXTRA = '©°▲▼□♥·…「」（），。、：；！？“”‘’《》—'


def table_chars():
    s = ''
    for f in ('text.def', 'fields.def'):
        with open(os.path.join(FW, 'ui', f), encoding='utf-8') as fh:
            for line in fh:
                if line.lstrip().startswith(('T(', 'F(')):
                    s += ''.join(re.findall(r'"([^"]*)"', line))
    return s


def gb2312():
    out = []
    for hi in range(0xB0, 0xF8):
        for lo in range(0xA1, 0xFF):
            try:
                out.append(bytes([hi, lo]).decode('gb2312'))
            except UnicodeDecodeError:
                pass
    return ''.join(out)


def conv(font, size, chars, name, fmt='lvgl', compress=False, folder=''):
    chars = ''.join(sorted(set(chars) - {'\n'}))
    ext = '.c' if fmt == 'lvgl' else '.bin'
    path = os.path.join(OUT, folder, name + ext)
    args = ['node', CONV, '--font', font, '--symbols', chars, '--size', str(size), '--bpp', '4', '--format', fmt,
            '-o', path, '--lv-include', 'lvgl.h', '--lv-font-name', name]
    if not compress:
        args.append('--no-compress')
    subprocess.run(args, check=True)
    if fmt == 'lvgl':
        with open(path, encoding='utf-8') as f:
            src = f.read().replace(font, os.path.basename(font)).replace(path, os.path.basename(path))
        with open(path, 'w', encoding='utf-8') as f:
            f.write(src.rstrip('\n') + '\n' if folder else src)
    return path, len(chars)


# (digits, Latin, Chinese subsets, Chinese full table) in px; the order inside each tuple is the order of
# ui_internal.h's NUM*/lat*/cn* slots, so slot i of the large set is 4/3 of slot i of the small set.
SMALL = ((30, 34, 40, 44, 52, 56, 72, 80), (13, 14, 16, 18), (14, 20, 24), 16)
LARGE = ((40, 45, 53, 59, 69, 75, 96, 107), (17, 19, 21, 24), (19, 27, 32), 21)
WVGA = ((60, 68, 80, 88, 104, 112, 144, 160), (26, 28, 32, 36), (28, 40, 48), 32)


def main():
    os.makedirs(os.path.join(OUT, 'wvga'), exist_ok=True)
    ui = table_chars()
    report = []
    sub = ui + ASCII + EXTRA
    for num, lat, cn, full in (SMALL, LARGE, WVGA):
        folder = 'wvga' if full == 32 else ''  # Keep new sizes out of SiFli's ui/fonts/*.c build.
        for px in num:
            if not any(p[0].endswith(f'ui_font_num{px}.c') for p in report):
                report.append(conv(LAT, px, '0123456789.:-/ ', f'ui_font_num{px}', folder=folder))
        for px in lat:
            report.append(conv(LAT, px, ASCII + '©°', f'ui_font_lat{px}', folder=folder))
        for px in cn:
            report.append(conv(CN, px, sub, f'ui_font_cn{px}', folder=folder))
        # LVGL's glyph descriptor holds a 20-bit bitmap offset (lv_font_fmt_txt.h), so one font can carry at most 1 MiB
        # of bitmaps: larger tables are split into parts, chained by ui_fonts_init through lv_font_t.fallback.
        latin = ''.join(chr(c) for c in range(0xC0, 0x100)) if full == 32 else ''  # Portuguese OSM labels
        chars = ''.join(sorted(set(gb2312() + sub + latin) - {chr(10)}))
        parts = {16: 1, 21: 2, 32: 4}[full]
        for i in range(parts):
            part = chars[i * len(chars) // parts:(i + 1) * len(chars) // parts]
            name = f'ui_font_cn{full}' + ('' if parts == 1 else 'abcd'[i])
            report.append(conv(CN, full, part, name, fmt='bin', compress=True))
            if os.path.getsize(report[-1][0]) >= 1 << 20:
                sys.exit(f'{name}.bin is over 1 MiB: cut the table into more parts')
    for src, dst in (('LICENSE-noto-cjk.txt', 'OFL-NotoSansSC.txt'), ('LICENSE-roboto.txt', 'OFL-RobotoCondensed.txt')):
        shutil.copyfile(os.path.join(TC, 'host', 'fonts', src), os.path.join(OUT, dst))   # OFL travels with the fonts
    for path, n in report:
        print(f'{os.path.relpath(path, FW)}: {n} glyphs, {os.path.getsize(path)} bytes')


if __name__ == '__main__':
    sys.exit(main())
