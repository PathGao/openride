"""Every enclosure dimension, in mm. Change numbers here only; enclosure.py derives the rest.

Frame: x to the right and y up as seen from the screen side (the rider), z out of the screen.
x = y = 0 is the board centre, z = 0 is the outside of the back cover.
Board outline, key, LED, GNSS patch, USB-C and sensor-hub positions are read from the mainboard PCB, the screen
adapter's outline and light sensor from the adapter PCB (board.py), not repeated here. The speaker spot is typed
here; test_fit checks it covers its spring contacts on the PCB.

Two cases on the same mainboard (OPENRIDE_CASE=28 or 35, build.sh builds both): the 2.8-inch short case and the
3.5-inch long case. The long case is as wide as its panel and runs past the board bottom to hold the a35 adapter
tail with its light sensor and speaker.
"""
import os

BOARD_PCB = "../mainboard/mainboard.kicad_pcb"
ADAPTER_PCB = {"28": "../adapter/a28/a28.kicad_pcb", "35": "../adapter/a35/a35.kicad_pcb"}
ADAPTER_GAP = 3.0        # DF12 mated height: mainboard F face to the adapter's part side (adapter parts face the board)
CASE = os.environ.get("OPENRIDE_CASE", "28")
CASES = {
    # KD028QVRMD073 outline drawing (50.50 x 69.70 +-0.2); active area centred left-right (3.65 each side)
    "28": dict(name="2.8 寸短壳", screen=(50.5, 69.7, 2.5), active=(43.2, 57.6), active_top=3.31, screen_top=22.0,
               patch=18.0, battery=(40.0, 62.0, 8.0), battery_y=-5.0, fpc="side",
               ),
    # KD035HVRPD288: 52.26 x 80.6 module, 48.96 x 73.44 active area; borders 1.65 top, 5.51 bottom (COG), thickness
    # 待规格书. Panel spot: mainboard gen.py SCREENS.
    "35": dict(name="3.5 寸长壳", screen=(52.26, 80.6, 2.8), active=(48.96, 73.44), active_top=1.65, screen_top=25.7,
               patch=25.0, battery=(40.0, 68.0, 8.0), battery_y=-8.4, fpc="bottom",
               fpc_w=22.0),
}
C = CASES[CASE]
# bottom edge (O1, user 2026-12-01): a bevel facing the rider along the front-bottom edge with K4 in its middle
BEVEL = 20.0                                  # normal tilted this far from -y toward the rider's eye (+z). It reaches
                                              # down until K4's cap sits on it; 20 deg (not 30-45) keeps the chin short
                                              # and puts 94 % of a press along K4's stem
FOREHEAD = C["screen_top"]   # board top to screen top (PROTOTYPE 12.2)

# --- part heights over the board (待核 until each part is chosen; the fit test uses the PCB courtyards) ---
F_HEIGHTS = [  # (footprint name contains, height on the F side, which faces the back)
    ("USB_C", 3.3, "XUNPU TYPEC-315DSL, v0.1 value"),
    ("JST_PH", 4.3, "PH 2.0 SMD side entry, 待核"),
    ("TestPoint", 0.0, "bare pads: debug spring pins and test points"),
    ("NPTH", 0.0, "locating hole: the post pin goes into it"),
    ("Fiducial", 0.0, "bare copper dot"),
    ("NetTie", 0.0, "copper only"),
    ("Ebyte_E73", 2.4, "E73-2G4M54LP, EByte manual"),
    ("LC29H", 2.5, "LCC module, 待核"),
    ("Hirose_DF12", 1.5, "DF12 receptacle: with the adapter's header, 3.0 mm mated (DF12 drawing)"),
    ("D_SOD-523", 0.7, "SOD-523, 0.6-0.7"),       # small chips at their real height: some sit under the a28 corner
    ("R_0402", 0.4, "chip resistor 0.35 +-0.05"),
    ("C_0402", 0.55, "MLCC, thickest 0402 class"),
    ("R_0603", 0.5, "chip resistor 0.45 +-0.05"),
    ("C_0603", 0.9, "MLCC, thickest 0603 class"),
]
B_HEIGHTS = [            # B side faces the rider
    ("GNSS_Patch", 4.0, "ceramic patch, PATCH x PATCH, thickness 待核 (U23)"),
    ("Speaker_Pads", 0.0, "pads only"),
]
ADP_HEIGHTS = [          # screen adapter parts, all on the side facing the mainboard (+z)
    ("Hirose_DF12", 1.5, "DF12 header, the other half of the 3.0 mm stack"),
    ("R_0402", 0.4, "chip resistor 0.35 +-0.05"),
    ("C_0402", 0.55, "MLCC, thickest 0402 class"),
    ("C_0603", 0.9, "MLCC, thickest 0603 class"),
    ("C_0805", 1.35, "MLCC, thickest 0805 class (10 uF)"),
    ("Hirose_FH", 2.0, "panel FPC connector, 待核"),
    ("TestPoint", 0.0, "bare pad"),
    ("ALS", 0.7, "ambient light sensor, 待核 (U23)"),
    ("Speaker_Pads", 0.0, "spring contacts: pads only"),
]
PATCH = C["patch"]       # GNSS patch edge: 18 mm in the short case, 25 mm in the long one (PROTOTYPE 2.6)
DEFAULT_H = 2.0          # any part on either side not listed above (passives, ICs, switches, connectors)
FRONT_PARTS_H = 4.5      # gap between battery and board F face, sized by the tallest F part under the battery (JST PH)
HUB_STRIP, HUB_CRT = 5.2, 0.25   # E73 antenna: top 5.2 mm of the 17.2 mm body (EByte manual); courtyard margin

BATTERY = C["battery"]   # behind the screen only, between the forehead and the chin (BOM Q8)
BATTERY_Y = C["battery_y"]
FOAM = 0.5               # foam pad between battery and back cover (pouch swelling)
SCREEN = C["screen"]
ACTIVE = C["active"]
ACTIVE_TOP = C["active_top"]   # module top edge to active area; the COG and FPC take the rest below it
# the body's bottom follows the lowest of the board and the screen adapter (the a35 tail), the bevel may push it lower
FIT = 0.3                # clearance per side around board, screen and battery

# --- inner shell (waterproof): front shell + back cover, radial seal on the cover's spigot ---
WALL = 2.5               # side and end walls: six 0.4 mm perimeters with no gap fill (watertight print, research 1.2)
FRONT_T = 2.0            # front wall; leaves a 0.8 mm ledge under the lens recess
BACK_T = 2.0             # back cover plate: flat outside, no boss (the spigot round its edge stiffens it)
EDGE_R = 1.0             # fillet on the front and back outer edges
CORNER_R = (3.0, 4.0)    # front-view corner radii: forehead corners, bottom corners

LENS_T, LENS_MARGIN, LENS_R = 1.0, 2.2, 2.0      # 1.0 mm PC (AR coated) glued into a front recess
APERTURE_MARGIN = 0.6

# radial seal (D7, 2026-12-01): 1.5 mm silicone cord glued into a groove round the outside of the back cover's
# spigot, squeezed against the front shell's inner wall when the cover goes in. Squeeze is set by the gland, not by
# screw force, so two screws are enough. The groove follows the spigot past the two screw bosses (cord glued, so it
# stays in the groove on the concave bends).
SEAL_CS = 1.5
SEAL_GAP = 0.15          # spigot outer face to shell inner face, per side
SEAL_GROOVE_D, SEAL_GROOVE_W = 1.05, 2.0         # radial depth, width along z: 20 % squeeze, 84 % fill
SPIGOT_T, SPIGOT_H = 2.2, 4.2                     # spigot wall thickness and height above the cover plate
SEAL_GROOVE_Z = 1.3      # groove's lower edge above the plate: clear of the lead-in
SEAL_LEAD = (0.4, 1.1)   # lead-in on the shell's mouth: radial, axial (20 deg; deeper than the 0.3 mm squeeze)
CENTRE_RIBS = (6, 2.0, 0.05)   # centring ribs on the spigot's top land: count, length, clearance per side

# screws (D6): the two mount screws go through the mount and the cover into heat-set inserts in two bosses of the
# front shell beside the battery: the only screws on the back. M2 x 6 pan head, M2 x 3.5 inserts (an M2.5 insert,
# 3.6-4.0 mm hole, leaves too little plastic outside it or pushes the boss into the battery: PROTOTYPE 13.3 E15).
SCREW_CLEAR, INSERT_D, INSERT_L = 2.3, 3.2, 3.5
SCREW_HEAD_D, SCREW_HEAD_H, SCREW_L = 3.5, 1.1, 4.0   # M2 ISO 7380 button head (hex socket), sunk in the back cover
SCREW_Y = 0.0            # both screws on this line, mirrored about x = 0
SCREW_SKIN = 1.1         # plastic outside the insert hole
BOSS_WALL = 0.8          # plastic inside the insert hole
BOSS_H = INSERT_L + 1.0
SEAL_BEND_R = 2.0        # rounding of the seal path where it leaves the wall round a boss

POST = 3.0               # back-cover posts press the board F face at spots free of parts
POSTS = [(-16.2, 37.7), (21.35, 33.7), (-5.0, -46.2), (-21.35, -46.2)]   # mainboard gen.py POSTS, front frame
RIB = 2.0                # front-shell ribs press the board B face opposite the forehead posts
RIBS = [(-16.2, 37.7), (21.35, 33.7)]

USB_OPEN = (12.8, 6.8, 2.0)      # opening for a cable overmold: length along y, height along z, corner radius
USB_H = 3.3

# keys (D3, 2026-12-01): slim rectangular caps, slightly proud of the side; side-push switches at the board edge.
# Each key is one TPU 95A print: cap, a membrane that fills the floor of a pocket in the wall and is bonded round its
# edge (the seal, nothing slides: research C1), and a stem through the wall to the switch, clear of its bore by 0.2.
KEY_CAP = (12.0, 6.0, 1.8)       # length along the wall, height along z, thickness: a capsule found with gloves on
KEY_K4_L = 15.0                  # (user 2026-12-02: no thin bars); K4 longer, with dots, the side keys dished
KEY_DISH = 0.25                  # side caps: cylindrical dish across their height
KEY_DOTS = (1.5, 0.3, 2.5)       # K4: two raised dots, d, height, +- along its length
KEY_PROUD = 1.0                  # cap face beyond the wall at rest: found with gloves on (research G1)
KEY_MEMBRANE = 0.5               # TPU 95A, bonded round its edge with PU / MS adhesive or primer + CA (not RTV)
KEY_CLEAR = 0.3                  # cap to pocket wall, per side: wide enough to rinse mud out
KEY_BOSS = (3.0, 1.2)            # cap's back boss is this much smaller than the cap (x, z): the rim around it is the stop
KEY_MOUTH = 0.4                  # drain chamfer step round the pocket's mouth
KEY_R = 2.8                      # cap corner radius: nearly a capsule
KEY_STEM, KEY_BORE = 1.8, 2.2
KEY_ACT_Z = 0.8          # switch actuator centre below the board F face (EVQP4HB3B planned, 待核 with its drawing)
KEY_GAP = 0.0            # stem tip on the actuator at rest: the 0.7 +-0.2 mm switch travel takes the print error;
                         # first parts in three stem lengths, -0.1 / 0 / +0.1
KEY_PRESS = 0.8          # cap stroke to the hard stop (cap rim on the membrane rim): past the switch's 0.7, before 0.9
KEY_TRAVEL = (0.7, 0.2)  # switch travel and its tolerance (EVQP4HB3B: 0.70 +-0.2 mm, 2.5 N)
KEY_STEM_MAX = 6.0           # free stem (wall to switch) at most this long: long-case K4 sits on the a35 tail (user)
FPC_CLEAR = 1.0              # K4's stem to the 3.5-inch FPC, at rest and pressed to the stop (user 2026-12-01)

# light windows: clear PC strips glued over slots on the outside of the recessed forehead wall (in the light cavity:
# water pressure presses them on)
WIN_H, WIN_PAD, WIN_T = 2.0, 3.0, 1.0            # slot height, length beyond the outer LED pads, strip thickness
WIN_LAP = 0.9            # clear strip overlap round the slot on each side
WIN_POCKET = 0.3         # locating pocket for the strip in the wall face
# ambient light sensor on the screen adapter (S3): short case through the mainboard's 2 mm hole, long case on the tail
# D3 (user 2026-12-01): a printed hole in the middle of the bezel under the screen with a clear rod in it, sealed with
# UV glue; the rod runs straight but tilted from the window to the sensor on the screen adapter (off the centre line).
ALS_ROD = (1.5, 0.05, 1.585)     # rod d (1.5 mm PC rod: PMMA's 1.49 leaks at the short case's tilt), clearance per side, n
ALS_SLEEVE = 0.6                 # opaque sleeve wall round the rod below the front wall (keeps backlight out)
ALS_DIE = 0.5                    # photodiode edge (ALS placeholder; 待核 U23)
# barometer vent (D4, user 2026-12-01): on the back, under the mount (lifted off the table when the device lies on its
# back), beside the battery so it opens straight onto the BMP581; ePTFE disc glued into a pocket on the cover's
# outside; a groove in the mount's inner face carries air and water out at the mount's lower edge.
VENT = (-22.1, None, 1.8, 7.6, 0.3)  # x, y (None: the BMP581's), hole width, membrane d (GORE VE90308, 3.3 x 7.6), thickness: under the
VENT_SLOT = 3.3                     # BMP581; the hole is a 1.8 x 3.3 slot along y, all the room between battery and seal

# speakers (user 2026-12-02): two small box speakers, one each side, standing between the battery and the side wall
# below the side keys, firing through the side wall: neither in the chin nor in the forehead. Each sits in a printed
# holder with a closed back chamber; its face presses a foam ring onto an ePTFE membrane clamped against the wall.
SPEAKER = (8.0, 5.0, 2.5)        # 0805-class box speaker (未选型): length along y, height along z, thickness along x
SPK_Y = -20.0                    # centre along y, both sides (below K5/K3, clear of the screw bosses at y 0)
SPK_Z0 = 1.2                     # speaker's lower edge above the seal spigot: its holder's floor clears the spigot
SPK_GASKET = 0.5                 # foam ring between speaker face and membrane: the front chamber
SPK_MEMBRANE = 0.15              # ePTFE acoustic membrane (>= 200 mbar, < 3 dB at 1-3 kHz; GAW334 or D7 class)
SPK_BACK = (1.0, 4.0, 0.8)       # back chamber: air behind the speaker, its extension along y each side, holder wall
# module 2.4 GHz antenna (BLE + Wi-Fi, PROTOTYPE 2.7): FPC antenna on the module's IPEX cable, stuck to the inside of
# the bottom end wall below the board, between the seal spigot and the bevel, far from the GNSS patch. 35 x 4 mm (未选型).
FPC_ANT = (35.0, 4.0, 0.2)       # length along x, height along z, thickness
ANT_CLEAR_BAT = 10.0             # battery foil at least this far from the antenna
ANT_CLEAR_GNSS = 50.0            # GNSS patch at least this far
RIM_FOAM = 0.3
# speaker outlet (user 2026-12-02): a capsule the size of a key cap in the side keys' line below them, recessed
# OUTLET_RECESS; inside it a staggered hole array running OUTLET_TILT down outward
OUTLET_RECESS, OUTLET_TILT = 0.6, 10.0
OUTLET_HOLE = (1.0, 1.6)          # hole d, pitch (staggered rows 1.39 apart): d 1.0 prints reliably (FDM)
                                           # outward (deg) so water drains out
SPK_BACK_MIN = 0.2               # cm3, placeholder floor for an 0805-class speaker: replace with the chosen part's (E10)

# --- outer parts: light block (official default, smoked translucent) and mood nameplate, flush with the shell ---
# The forehead light band was cancelled by DESIGN 2026-12-02 (the band moves to the chin); this geometry stays until
# the part drawings are signed off and replace it.
# Light block (D1, user 2026-12-01): over the forehead (shoulders and top), its outer and front faces continue the
# body's (same outline, same front plane); only the material and thin seams set it apart. It is a cover (front and
# outer side) over a light cavity whose floor and inner wall are the inner shell (white). Ribs from the shell split
# the cavity into three zones and touch the cover's inner faces (no slit in the cover: C1 pending). Held by one hidden
# snap beside each rib; a rail on the cavity floor locates the cover's side wall.
LE_EXTRA = 2.2           # forehead outline beyond the side walls' offset: a narrow band (sketch), room for cavity + cover
LE_BAND = 6.5            # band width on the front (user 2026-12-02);
                         # it reaches inward over the sealed forehead wall, the nameplate shrinks with it
WALL_LE = 1.2            # recessed forehead wall (carries the windows; the seal is lower down)
LE_CT = 1.0              # cover thickness, front and side (light-uniformity: 1.0-1.5; 1.0 is the brighter end)
LE_TRANSMISSION = 0.35   # visible transmission of the band's smoke grey at LE_CT (user 2026-12-01; chips at 25/35/50 %)
SWATCHES = (25, 35, 50)  # % transmission of the three test chips
SWATCH = (20.0, None)    # chip edge (mm); thickness is LE_CT
LE_D_MIN = 7.0           # LED centre to the cover's outer face, at least (light-uniformity, 2 LEDs per zone)
LE_GAP = 0.15            # block to shell, per side
LE_LIP, LE_LIP_T = 0.4, 0.4      # band's lip over the nameplate's top and shoulder edges: width, thickness
LE_RIB_T = 1.2           # rib thickness (along x)
LE_SLOT = 0.15           # clearance per side between the locating rail and the cover side
LE_RAIL = (0.8, 0.8)     # rail on the cavity floor: width, height
BAND_LIFT = 0.15         # the band stands this far off the cavity floor's ledge: the seam all round drains the cavity
SNAP_W, SNAP_T, SNAP_D = 1.2, 1.0, 0.3   # snap tab width (radial), thickness (x), hook depth = deflection when fitting
SNAP_HOOK = 1.4          # hook height (z) at the tab tip: lead-in and return faces must not meet
SNAP_RAMP = 30.0         # lead-in angle from the push direction (deg)
SNAP_RETURN = 60.0       # return face angle: the block pulls off by hand at the shoulder seams
SNAP_EPS_MAX = 0.010     # max bending strain (PETG/PC printed, bending across layer lines)
# shoulder snaps (DESIGN 2026-12-02): at each shoulder's lower end a leg of the band reaches down past the ledge into a
# blind pocket in the shell's side wall; a bump on its outer face clicks into a recess in the pocket's outer wall. Pinch
# the shoulders to pull the band off. The leg is the spring.
LEG = (3.0, 0.5, 4.0, 0.2)    # length along the shoulder, thickness, depth below the ledge, bump height
LEG_SKIN = 0.65               # side wall's outer skin beside the leg (0.45 at the recess)
E_BLOCK, MU = 2000.0, 0.3   # PETG modulus (MPa), friction on ASA (rough)
NP_T = 0.8               # nameplate pocket depth: the nameplate's face is flush with the front
# nameplate hold (user 2026-12-02: no metal, no magnet, no tool, nothing visible): a tongue on its back at the lower
# edge slides into a slot under the front shell's strip, the band's lip holds the other three edges; it stands NP_GAP
# off the pocket floor on crush ribs so it neither rattles nor gets pushed up
NP_GAP = 0.2
NP_TONGUE = (1.5, 0.5, 2.0)   # reach under the strip, thickness, inset from the lower edge's ends
NP_RIB = (0.8, 3)            # ribs along y on the back, on the pocket floor: width, count (printed 0.05 proud: crush)
NP_TEXT, NP_TEXT_SIZE, NP_TEXT_Y, NP_RELIEF = "OpenRide", 3.5, 44.0, -0.3   # text: change freely; engraved (< 0)
# light-uniformity estimate (PROTOTYPE 13.4): each LED a point source where its light enters the cavity, Lambert
# receiver on the cover's front face, exp(-d / LE_MFP) loss, min / max along the band's centre line. It ranks layouts;
# absolute numbers come from the Monte Carlo model (docs/research/light-uniformity.md) and the first print.
LE_MFP = 12.0
LE_UNIFORM = {"top": 0.7, "left": 0.42, "right": 0.42}     # floors with all 12 pads fitted
LE_UNIFORM_FIT = {"top": 0.28, "left": 0.6, "right": 0.6}  # floors with the 6 fitted pads (the two outer of each zone)

# Garmin quarter-turn (D6): its own part (mount adapter), swapped for another standard's. Device (male) side, numbers
# from github.com/VoltageSolutions/ControllerCyclingMounts (tested on a genuine cradle; CC-BY-SA, dimensions only) and
# github.com/gazhay/quickturnScad (CC0).
MOUNT_Y = 0.0
MOUNT_BASE = (33.0, 1.0)         # round platform under the neck: d, height
MOUNT_NECK_D, MOUNT_NECK_H = 24.9, 1.8           # neck d; platform face to tab underside (1.5 root - 1.95 tip measured)
MOUNT_TAB_SPAN, MOUNT_TAB_T, MOUNT_TAB_W = 28.6, 1.85, 11.0   # tip to tip, thickness, width (parallel edges)
MOUNT_DETENT = (4.0, 12.0, 1.0, 2.8, 1.0)        # wedge groove along the tabs: r0, r1, width at r0 and r1, depth
MOUNT_ROOT_R = 0.8       # neck and platform roots; the cradle is printed in one with the back cover, outer face on the
                         # bed, so the tabs carry load within layers (user 2026-12-02: no separate adapter)

MATERIAL = "ASA 浅灰白哑光"  # inner shell, back cover and mount: light grey-white, matte (user 2026-12-01; white where it
                         # lines the light cavity; thermal audit: a black front shell reaches 85 °C at 60 °C in sun); light block PETG or PC (PETG softens
                         # ~70 °C: PC for hot climates); nameplate ASA or PC; keys TPU 95A; never PLA, never PMMA
POST_PIN = (1.4, (1, 3))  # locating pin diameter on posts 1 and 3, into the board's 1.6 mm NPTH holes (dft F5)
