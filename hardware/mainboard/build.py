"""Export an editable pin-level study and a board outline. No fab output."""
import csv
import math
import json
from collections import Counter
from uuid import NAMESPACE_URL, uuid5
from display import check_display
from design import HERE, MECH, make_parts


def uid(name):
    return str(uuid5(NAMESPACE_URL, 'openride/v3/' + name))


def usb_guides():
    with (HERE / 'usb.csv').open(newline='') as f:
        return list(csv.DictReader(f))


def check(parts):
    def nets(ref):
        return [pin['net'] for pin in parts[ref]['pins'].values()]

    usb = parts['J1']['pins']
    guides = usb_guides()
    assert len(guides) == len(usb) == 16
    assert {row['pad']: row['net'] or None for row in guides} == {
        pad: pin['net'] for pad, pin in usb.items()}
    assert parts['J1']['value'] == 'GT-USB-9069B'
    for pad in ('A12B1', 'A1B12'):
        assert usb[pad]['net'] == 'GND'
    for pad in ('A4B9', 'A9B4'):
        assert usb[pad]['net'] == 'VBUS'
    assert all(usb[f'MP{i}']['net'] is None for i in range(1, 5))
    for face, cc, ref in [('A', 'CC1', 'R3'), ('B', 'CC2', 'R4')]:
        assert [usb[face+i]['net'] for i in '5678'] == [cc, 'USB_P', 'USB_N', None]
        assert set(nets(ref)) == {cc, 'GND'} and parts[ref]['value'] == '5.1k'
    assert set(nets('R1')) == {'USB_P', 'USB_DP'}
    assert set(nets('R2')) == {'USB_N', 'USB_DM'}
    assert not any(parts[r]['dnp'] for r in ('J1', 'R1', 'R2', 'R3', 'R4'))

    pads = parts['U9']['pins']
    for pad, net in {30:'PSRAM_1V8',34:'PSRAM_1V8',35:'PSRAM_1V8',39:'VDD_SPI',
                     44:'USB_DP',45:'USB_DM',49:'LCD_D15',81:'GND'}.items():
        assert pads[str(pad)]['net'] == net, (pad, net)
    assert len(pads) == 81
    assert [pads[i]['net'] for i in ('46','47')] == ['KEY2','KEY3']
    assert parts['U1']['pins']['5']['net'] == 'VBUS'
    assert nets('Y2') == ['XOUT','GND','XTAL_N','GND']
    for ref, pair in [('R11', ['BB_OUT','BB_FB']), ('R12', ['BB_FB','GND'])]:
        assert nets(ref) == pair
    high, low = (float(parts[ref]['value'].removesuffix('k 0.1%')) for ref in ('R11','R12'))
    # PWM regulation and FB bias at DC. Does not include load steps or switch drop.
    assert .495*(1+high*.999/(low*1.001)) - high*1.001*.0001 > 3.1
    assert .505*(1+high*1.001/(low*.999)) + high*1.001*.0001 < 3.3
    bus = [*range(14,18), *range(19,27), 69,70,48,49]
    assert [pads[str(p)]['net'] for p in bus] == [f'LCD_D{i}' for i in range(16)]
    for pad,net in zip([53,56,57,58], ['LCD_PCLK','LCD_DE','LCD_HS','LCD_VS']):
        assert pads[str(pad)]['net'] == net
    assert not any('WIFI' in (pin['net'] or '') for p in parts.values() for pin in p['pins'].values())
    assert set(nets('R102')) == {'LCD_D15', '+3V3'}
    assert nets('J3')[:3] == ['BATP','TS','GND'] and not parts['J3']['dnp']
    check_display(parts)
    counts = Counter(net for ref in parts for net in nets(ref) if net)
    assert all(count > 1 for count in counts.values()), [k for k,v in counts.items() if v < 2]
    assert len(MECH['leds']) == 12
    channels = {p['name']:p['net'] for p in parts['U21']['pins'].values()}
    for i, (ref, *_) in enumerate(MECH['leds']):
        assert not parts[ref]['dnp']
        for j, color in enumerate('RGB', 1):
            net = f'LED{i}_{color}'
            assert counts[net] == 2 and channels[f'OUT{3*i+j}'] == net == parts[ref]['pins'][color]['net']


def mm(v):
    return f'{v*1.27:.3f}'


def schematic(parts):
    out = [f'''(kicad_sch (version 20250114) (generator "openride") (uuid "{uid('sheet')}")
 (paper "A0") (title_block (title "OpenRide v3 | PIN STUDY ONLY - NO FOOTPRINTS")
 (comment 1 "X5 RF interface open / DISPLAY PINOUT UNDER REVIEW")) (lib_symbols''']
    placed = []
    fx = '(effects (font (size 1 1)))'
    x, top = 50, 28
    group = None
    ordered = sorted(parts.items(), key=lambda item: (
        item[1]['group'] if item[1]['group'] != 's31' else '0', -len(item[1]['pins'])))
    for ref,p in ordered:
        pins = p['pins']
        rows = (len(pins)+1)//2
        if top + 2*rows + 14 > 610:
            x, top, group = x+86, 28, None
        assert x < 890
        if group != p['group']:
            group = p['group']
            placed.append(f'(text "{group.upper()}" (exclude_from_sim no) (at {mm(x)} {mm(top)} 0) (effects (font (size 2 2))) (uuid "{uid(ref+"-title")}"))')
            top += 7
        y = top + rows + 2
        value = json.dumps(p['value'], ensure_ascii=False)
        physical = 'no' if group == 'ports' else 'yes'
        attrib = f'(in_bom {physical}) (on_board {physical})'
        out.append(f'''(symbol "OR3:{ref}" {attrib}
 (property "Reference" "{ref}" (at 0 {mm(rows+2)} 0) {fx})
 (property "Value" {value} (at 0 {mm(-rows-2)} 0) {fx})
 (symbol "{ref}_0_1" (rectangle (start -20.32 {mm(rows)}) (end 20.32 {mm(-rows)})
 (stroke (width 0.254) (type default)) (fill (type background))))
 (symbol "{ref}_1_1"''')
        instances = []
        for i,(num,pin) in enumerate(pins.items()):
            side = -1 if i < rows else 1
            angle = 0 if side == -1 else 180
            dy = rows-1-2*(i%rows)
            name = json.dumps(pin['name'] or '~', ensure_ascii=False)
            out.append(f'(pin passive line (at {mm(side*20)} {mm(dy)} {angle}) (length 5.08) (name {name} {fx}) (number "{num}" {fx}))')
            ident = ref + '.' + num
            instances.append(f'(pin "{num}" (uuid "{uid(ident)}"))')
            pos = f'{mm(x+20*side)} {mm(y-dy)}'
            net = pin['net']
            if net:
                align = 'right' if side < 0 else 'left'
                placed.append(f'(label "{net}" (at {pos} {180-angle}) (effects (font (size 1 1)) (justify {align} bottom)) (uuid "{uid(ident+"net")}"))')
            else:
                placed.append(f'(no_connect (at {pos}) (uuid "{uid(ident+"nc")}"))')
        out.append('))')
        dnp = 'yes' if p['dnp'] else 'no'
        placed.append(f'''(symbol (lib_id "OR3:{ref}") (at {mm(x)} {mm(y)} 0) (unit 1) {attrib} (dnp {dnp}) (uuid "{uid(ref)}")
 (property "Reference" "{ref}" (at {mm(x)} {mm(y-rows-2)} 0) {fx})
 (property "Value" {value} (at {mm(x)} {mm(y+rows+2)} 0) {fx})
 {' '.join(instances)}
 (instances (project "mainboard-v3" (path "/{uid('sheet')}" (reference "{ref}") (unit 1)))))''')
        top = y+rows+6
    symbols = '\n'.join(out[1:]).replace('(symbol "OR3:', '(symbol "')
    (HERE/'OR3.kicad_sym').write_text(f'(kicad_symbol_lib (version 20241209) (generator "openride")\n{symbols}\n)\n')
    return '\n'.join(out + [')'] + placed + ['(sheet_instances (path "/" (page "1"))))',''])


def pcb(m):
    out = ['''(kicad_pcb
	(version 20241229)
	(generator "pcbnew")
	(generator_version "9.0")
	(general
		(thickness 1)
		(legacy_teardrops no)
	)
	(paper "A4")
	(layers
		(0 "F.Cu" signal)
		(4 "In1.Cu" power)
		(6 "In2.Cu" mixed)
		(2 "B.Cu" signal)
		(9 "F.Adhes" user "F.Adhesive")
		(11 "B.Adhes" user "B.Adhesive")
		(13 "F.Paste" user)
		(15 "B.Paste" user)
		(5 "F.SilkS" user "F.Silkscreen")
		(7 "B.SilkS" user "B.Silkscreen")
		(1 "F.Mask" user)
		(3 "B.Mask" user)
		(17 "Dwgs.User" user "User.Drawings")
		(19 "Cmts.User" user "User.Comments")
		(21 "Eco1.User" user "User.Eco1")
		(23 "Eco2.User" user "User.Eco2")
		(25 "Edge.Cuts" user)
		(27 "Margin" user)
		(31 "F.CrtYd" user "F.Courtyard")
		(29 "B.CrtYd" user "B.Courtyard")
		(35 "F.Fab" user)
		(33 "B.Fab" user)
		(39 "User.1" user)
		(41 "User.2" user)
		(43 "User.3" user)
		(45 "User.4" user)
	)''']
    def pos(x, y):
        return f'{100+x:.6f} {45+y:.6f}'
    def draw(geometry, layer='Edge.Cuts'):
        out.append(f'(gr_{geometry} (stroke (width 0.1) (type default)) (layer "{layer}") (uuid "{uid(geometry)}"))')
    w,t,b,c,r = m['width']/2,m['top'],m['bottom'],m['top_chamfer'],m['bottom_radius']
    draw(f'line (start {pos(c-w,t)}) (end {pos(w-c,t)})')
    draw(f'line (start {pos(r-w,b)}) (end {pos(w-r,b)})')
    for side in [-1,1]:
        draw(f'line (start {pos(side*(w-c),t)}) (end {pos(side*w,t+c)})')
        draw(f'line (start {pos(side*w,t+c)}) (end {pos(side*w,b-r)})')
        d = r*(1-2**-0.5)
        draw(f'arc (start {pos(side*w,b-r)}) (mid {pos(side*(w-d),b-d)}) (end {pos(side*(w-r),b)})')
    def box(x,y,a,h):
        draw(f'rect (start {pos(x-a/2,y-h/2)}) (end {pos(x+a/2,y+h/2)})','Dwgs.User')
    x,y,_ = m['gnss']
    box(x,y,*m['gnss_max'][:2])
    for _, x, y, angle in m['leds']:
        c1, s1 = math.cos(math.radians(angle)), math.sin(math.radians(angle))
        corners = [pos(x+a*c1-b*s1,y+a*s1+b*c1) for a,b in [(-1.5,-1),(1.5,-1),(1.5,1),(-1.5,1)]]
        for start, end in zip(corners, corners[1:] + corners[:1]):
            draw(f'line (start {start}) (end {end})','Dwgs.User')
        draw(f'line (start {pos(x,y)}) (end {pos(x+s1*1.3,y-c1*1.3)})','Dwgs.User')
    for side,key in [(-1,'keys_left_y'),(1,'keys_right_y')]:
        for y in m[key]:
            box(side*(w-1.5),y,3,5)
    # Switch faces the rider, USB receptacle sits on the opposite PCB side.
    box(m['chin_key_x'], b-1, 5, 2)
    usb = m['usb']
    box(usb['x'], usb['y'], usb['width'], usb['length'])
    # Mechanical guides on Dwgs.User only. Plating, slots and orientation need approval.
    for row in usb_guides():
        x = usb['x'] + float(row['dx_right'])
        y = usb['y'] + float(row['dy_down'])
        a, h = float(row['guide_x']), float(row['guide_y'])
        assert abs(x)+a/2 < w and t+h/2 < y < b-h/2
        if row['guide_not_fab'] == 'circle':
            draw(f'circle (center {pos(x,y)}) (end {pos(x+a/2,y)})', 'Dwgs.User')
        else:
            box(x,y,a,h)
    out.append(f'(gr_text "OPENRIDE V3   /   OUTLINE ONLY" (at {pos(0,48)}) (layer "Dwgs.User") (uuid "{uid("note")}") (effects (font (size 1 1) (thickness 0.15))))')
    return '\n'.join(out+[')',''])


if __name__ == '__main__':
    parts = make_parts()
    check(parts)
    (HERE/'mainboard-v3.kicad_sch').write_text(schematic(parts))
    (HERE/'mainboard-v3.kicad_pcb').write_text(pcb(MECH))
    with (HERE/'connections.csv').open('w',newline='') as f:
        writer = csv.writer(f, lineterminator='\n')
        writer.writerow(['group','ref','value','dnp','pad_or_logical_port','name','net'])
        for ref,part in parts.items():
            for pad,pin in part['pins'].items():
                writer.writerow([part['group'],ref,part['value'],int(part['dnp']),pad,pin['name'],pin['net']])
    print(f'{len(parts)} symbols. Pin checks passed. No ERC/DRC.')
