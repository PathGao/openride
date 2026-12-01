"""Every enclosure dimension, in mm. Change numbers here only; enclosure.py derives the rest.

Frame: x to the right and y up as seen from the screen side (the rider), z out of the screen.
x = y = 0 is the board centre, z = 0 is the outside of the back cover.
Board outline, key, LED, GNSS patch and USB-C positions are read from the mainboard PCB, the screen adapter's
outline and light sensor from the adapter PCB (board.py), not repeated here. The speaker spot is typed here;
test_fit checks it covers its spring contacts on the PCB.

Two cases on the same mainboard (OPENRIDE_CASE=28 or 35, build.sh builds both): the 2.8-inch short case and the
3.5-inch long case. The long case is as wide as its panel and runs past the board bottom to hold the a35 adapter
tail with its light sensor and speaker; the battery takes what the bottom posts leave of the extra length.
"""
import os

BOARD_PCB = "../mainboard/mainboard.kicad_pcb"
ADAPTER_PCB = {"28": "../adapter/a28/a28.kicad_pcb", "35": "../adapter/a35/a35.kicad_pcb"}
ADAPTER_GAP = 3.0        # DF12 mated height: mainboard F face to the adapter's part side (adapter parts face the board)
CASE = os.environ.get("OPENRIDE_CASE", "28")
CASES = {
    # KD028QVRMD073 outline drawing (50.50 x 69.70 +-0.2); active area centred left-right (3.65 each side)
    "28": dict(name="2.8 寸短壳", screen=(50.5, 69.7, 2.5), active=(43.2, 57.6), active_top=3.31, screen_top=22.0,
               patch=18.0, battery=(40.0, 62.0, 8.0), battery_y=-5.0, body_bot=None, fpc="side",
               side_screws=(24.5, -4.0, -32.0), speaker=(-4.0, -47.0), spk_rim=(-19.5, 3.5, -41.5, 1.0)),
    # KD035HVRPD288: 52.26 x 80.6 module, 48.96 x 73.44 active area (HVGA 3.5-inch class); top border and thickness
    # 待规格书. Panel spot: mainboard gen.py SCREENS (3.7 mm lower than the 2.8-inch panel, 25 x 25 patch above it).
    "35": dict(name="3.5 寸长壳", screen=(52.26, 80.6, 2.8), active=(48.96, 73.44), active_top=2.0, screen_top=25.7,
               patch=25.0, battery=(40.0, 68.0, 8.0), battery_y=-8.4, body_bot=-73.2, fpc="bottom",
               side_screws=(24.5, -4.0, -32.0, -58.0), speaker=(14.6, -67.5), spk_rim=(7.0, 22.5, -62.0, 1.0)),
}
C = CASES[CASE]
FOREHEAD = C["screen_top"]   # board top edge to screen top (PROTOTYPE 12.2)

# --- part heights over the board (待核 until each part is chosen; the fit test uses the PCB courtyards) ---
F_HEIGHTS = [  # (footprint name contains, height on the F side, which faces the back)
    ("USB_C", 3.3, "XUNPU TYPEC-315DSL, v0.1 value"),
    ("JST_PH", 4.3, "PH 2.0 SMD side entry, 待核"),
    ("TestPoint", 0.0, "bare pads: debug spring pins and test points"),
    ("NPTH", 0.0, "locating hole: the post pin goes into it"),
    ("Fiducial", 0.0, "bare copper dot"),
    ("NetTie", 0.0, "copper only"),
    ("Garmin_D52M", 2.5, "D52M, 待核 (U22)"),
    ("LC29H", 2.5, "LCC module, 待核"),
    ("Antenna", 0.1, "PCB trace antenna: kept as a thin solid so no post or rib lands on it"),
    ("Hirose_DF12", 1.5, "DF12 receptacle: with the adapter's header, 3.0 mm mated (DF12 drawing)"),
]
B_HEIGHTS = [            # B side faces the rider
    ("GNSS_Patch", 4.0, "ceramic patch, PATCH x PATCH, thickness 待核 (U23)"),
    ("Speaker_Pads", 0.0, "pads only"),
]
ADP_HEIGHTS = [          # screen adapter parts, all on the side facing the mainboard (+z)
    ("Hirose_DF12", 1.5, "DF12 header, the other half of the 3.0 mm stack"),
    ("Hirose_FH", 2.0, "panel FPC connector, 待核"),
    ("TestPoint", 0.0, "bare pad"),
    ("ALS", 0.7, "ambient light sensor, 待核 (U23)"),
    ("Speaker_Pads", 0.0, "spring contacts: pads only"),
]
PATCH = C["patch"]       # GNSS patch edge: 18 mm in the short case, 25 mm in the long one (PROTOTYPE 2.6)
DEFAULT_H = 2.0          # any part on either side not listed above (passives, ICs, switches, connectors)
FRONT_PARTS_H = 4.5      # gap between battery and board F face, sized by the tallest F part under the battery

BATTERY = C["battery"]   # behind the screen only, between the forehead and the bottom posts (BOM Q8)
BATTERY_Y = C["battery_y"]
FOAM = 0.5               # foam pad between battery and back cover
SCREEN = C["screen"]
ACTIVE = C["active"]
ACTIVE_TOP = C["active_top"]   # module top edge to active area; the COG and FPC take the rest below it
BODY_BOT = C["body_bot"]       # long case: cavity bottom (before FIT), below the board bottom
FIT = 0.3                # clearance per side around board, screen and battery

# --- inner shell (waterproof): front shell + back cover with a face seal ---
WALL = 2.5               # side walls; also the seal land (seal groove sits on its centre line)
FRONT_T = 2.0            # front wall; leaves a 0.8 mm ledge under the lens recess
BACK_T = 2.5             # back cover plate
EDGE_R = 1.0             # fillet on the front and back outer edges

LENS_T, LENS_MARGIN, LENS_R = 1.0, 2.2, 2.0      # 1.0 mm PC (AR coated) glued into a front recess
APERTURE_MARGIN = 0.6

SEAL_CORD = 1.0          # silicone cord in a face groove on the back cover, under the wall centre line
SEAL_GROOVE_W, SEAL_GROOVE_D = 1.3, 0.75         # ~25 % squeeze
SEAL_TO_INSERT = 0.55    # plastic between seal groove and insert hole
SCREW_CLEAR, INSERT_D, INSERT_L = 2.3, 3.2, 3.5  # M2 x 6 pan head into M2 x 3 heat-set inserts
SCREW_HEAD_D, SCREW_HEAD_H = 4.0, 1.4
SCREW_BOTTOM_X = 16.0    # bottom end: 2 screws either side of K4; top end: 1 screw between the top LEDs
SIDE_SCREWS_Y = C["side_screws"]  # bosses beside the battery, below 11 mm (under the adapter); top pair clear of the D52M keepout
SIDE_BOSS_L = 10.0
SCREW_PITCH_MAX = 40.0   # max gap between neighbouring screws round the seal; rule of thumb, 待核 in the soak test

POST = 3.0               # back-cover posts press the board F face at spots free of parts
POSTS = [(-15.0, 41.1), (15.0, 40.8), (-9.0, -44.4), (-1.4, -49.6)]   # mainboard gen.py POSTS, front frame
RIB = 2.0                # front-shell ribs press the board B face opposite the forehead posts
RIBS = [(-15.0, 41.1), (15.0, 40.8)]

USB_OPEN = (12.8, 6.8, 2.0)      # opening for a cable overmold: length along y, height along z, corner radius
USB_H = 3.3

# keys (docs/design/ui.md 00-keys): side-push switches at the board edge, plungers with a 2 x 1 O-ring each
KEY_BORE, KEY_CAP_D, KEY_BOSS_D, KEY_BOSS_H, KEY_CAP_DEPTH = 4.0, 7.0, 9.0, 2.0, 1.2
KEY_ACT_Z = 0.8          # switch actuator centre below the board F face (EVQP7C class, 待核 U21)
KEY_GAP = 0.05           # plunger tip to actuator at rest
KEY_PRESS = 0.35         # cap stroke before it bottoms: gap + switch travel ~0.25 (待核 U21) + margin
KEY_GUIDE = (5.5, 2.5, 6.0)  # guide web for a plunger with more than 6 mm of free shaft (long-case K4): width, thickness
PLUNGER_SHAFT, PLUNGER_GROOVE_D, PLUNGER_GROOVE_W = 3.8, 2.3, 1.3

# light windows in the inner shell: clear PC strips glued into pockets on the inside of the wall
WIN_H, WIN_PAD, WIN_T = 2.0, 3.0, 1.0            # slot height, length beyond the outer LEDs, strip thickness
WIN_LAP = 0.9            # clear strip overlap round the slot on each side
# ambient light sensor on the screen adapter (S3): short case through the mainboard's 2 mm hole, long case on the tail
ALS_HOLE, ALS_WIN_D, ALS_WIN_T, ALS_TUBE = 1.5, 4.5, 1.0, (5.0, 6.6)   # front-wall hole, clear disc d and thickness, light-shield tube ID/OD
VENT = (-16.5, 36.0, 2.0, 6.0)   # barometer vent: x, y, hole d, ePTFE membrane pocket d (front wall, under the nameplate)

# speaker (未选型, U23/U24): placeholder envelope; outlet below the screen, facing the rider and tilted down
SPEAKER = (13.0, 8.0, 3.0)
SPEAKER_XY = C["speaker"]        # short case: over the mainboard pads (J7); long case: over the a35 contacts (J3)
SPK_GASKET = 0.5                 # foam ring between speaker face and front wall: the front chamber
SPK_FRAME = 0.8                  # frame round the speaker, separates front and back chambers
SPK_RIM = C["spk_rim"]           # back-chamber box: x0, x1, top y, wall; closes on the board (short) or adapter (long)
SPK_BASE = "board" if CASE == "28" else "adapter"   # through foam

# module 2.4 GHz antenna (BLE + Wi-Fi, PROTOTYPE 2.7): FPC antenna on the module's IPEX cable, stuck to the inside of
# the bottom end wall below the board, far from the GNSS patch. 35 x 9 mm FPC antenna class (未选型, BOM 待核).
FPC_ANT = (35.0, 9.0, 0.2)       # length along x, height along z, thickness
FPC_ANT_Z0 = 3.0                 # bottom edge above the outside of the back cover
ANT_CLEAR_BAT = 10.0             # battery foil at least this far from the antenna
ANT_CLEAR_GNSS = 50.0            # GNSS patch at least this far
RIM_FOAM = 0.3
OUTLET = (7.0, 0.8, (-1.6, 0.0, 1.6), 30.0)  # slot length along x, width, offsets along y, tilt down (deg)
MEMBRANE_POCKET = (11.0, 6.0, 0.3)
SPK_BACK_MIN = 0.4               # cm3, placeholder floor: replace with the chosen speaker's required back volume (E10)

# --- outer parts: light block (official default, smoked translucent) and mood nameplate ---
# Light block (user 2026-12-01): one piece over the forehead trapezoid with a small trapezoid window in the middle that
# shows the inner shell and the nameplate; three zones (left shoulder, top, right shoulder) split by two opaque ribs
# that grow from the inner shell. Located by the 凵: a wide plate on the shell top face spanning the ribs (bottom
# stroke) and the two taller ribs (sides), both into slots in the block; held by one cantilever snap at the lower
# end of each shoulder. Pressed on along -z, pried off at the shoulder ends. PETG or PC, never PMMA.
LE_T = 3.5               # rim thickness beyond the inner shell
LE_BAND = 4.0            # front band over the shell face, outer edge to window
LE_SKIRT = 4.0           # block runs this far down the straight sides below the shoulders (room for the snaps)
LE_FLANGE, LE_FLANGE_T = 1.5, 0.8    # flange over the nameplate edge round the window
LE_CAP = 0.8             # block material over the rib tops (rim outer face and front face stay one piece)
LE_RIB_T = 1.2           # rib thickness (along x)
LE_PLATE = (1.5, 1.6)    # locating plate: height above the shell top face (y), thickness (z); lower than the ribs
LE_SLOT = 0.15           # clearance per side round plate and ribs in their slots (PETG/PC print)
LE_GAP = 0.15            # rim inner face to the shell wall
SNAP_W, SNAP_T, SNAP_D = 4.0, 1.4, 0.45  # snap beam width (y), thickness (x), hook depth = deflection when fitting
SNAP_HOOK = 1.2          # hook height (z) at the beam tip
SNAP_SLIT = 0.6          # slit freeing the beam from the rim
SNAP_RAMP = 30.0         # lead-in angle from the push direction (deg)
SNAP_EPS_MAX = 0.010     # max bending strain: printed front face down, the beam bends across the layer lines
E_BLOCK, MU = 2000.0, 0.3   # PETG modulus (MPa), friction on ASA (rough)
NP_T, NP_THIN, NP_TONGUE_T = 1.6, 0.8, 0.8
NP_TEXT, NP_TEXT_SIZE, NP_TEXT_Y, NP_RELIEF = "OPENRIDE", 3.5, 44.0, -0.3   # text: change freely; engraved (< 0) over the patch
NP_HOLE_VENT = 2.5
# light-uniformity estimate (PROTOTYPE 13.4): each LED a point source where its light leaves the shell window, Lambert
# receiver on the block's front face, exp(-d / LE_MFP) loss, min / max along the face's centre line. It ranks layouts;
# absolute numbers 待实测 (LE_MFP of frosted smoked PETG from a photo of the first print, ray tracing in hardware/optics).
LE_MFP = 12.0
LE_UNIFORM = {"top": 0.6, "left": 0.25, "right": 0.25}   # floors the 12-LED layout meets (shoulders: span-limited)

# Garmin quarter-turn, device (male) side. Garmin publishes no drawing; community measurements:
# kapycad.com/en/learn/standards/garmin-quarter-turn, github.com/gazhay/quickturnScad (CC0).
MOUNT_Y = 0.0
MOUNT_NECK_D, MOUNT_NECK_H = 25.0, 3.0
MOUNT_TAB_SPAN, MOUNT_TAB_T, MOUNT_TAB_DEG = 28.4, 1.75, 40.0
MOUNT_ROOT_R = 0.5       # fillet where the neck meets the plate; larger eats the cradle lips' space
# D5 (user 2026-12-01): the mount is its own part, replaceable. A plate under the neck takes four M2 screws into
# heat-set inserts in a pad on the back cover; the insert holes are blind (no path into the cavity) and sit outside
# the neck so a screwdriver reaches them; heads sink flush into the plate so the cradle slides over them.
MOUNT_PLATE = (36.0, 28.0, 2.5)  # x, y, thickness
MOUNT_PAD_H = 2.0                # pad on the back cover outer face that holds the inserts
MOUNT_SCREWS = [(sx * 15.5, sy * 9.0) for sx in (-1, 1) for sy in (-1, 1)]   # from the neck axis
MOUNT_FLOOR_MIN = 0.8            # plastic left between an insert hole and the cavity

MATERIAL = "ASA"         # inner shell and mount, light colour on the front (thermal audit: black front shell 85 °C at 60 °C
                         # ambient in sun); light block PETG or PC (PETG softens ~70 °C: PC for hot climates);
                         # nameplate ASA or PC; never PLA, never PMMA
POST_PIN = (1.4, (1, 3))  # locating pin diameter on posts 1 and 3, into the board's 1.6 mm NPTH holes (dft F5)
