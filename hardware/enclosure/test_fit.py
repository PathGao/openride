import math
import unittest
from enclosure import BAND, BOARD, H, T, W, block, parts, check


class Assembly(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.model = parts()

    def test_fit(self):
        check(self.model)
        self.assertEqual(len(BOARD['leds']), 12)
        self.assertEqual(len(BOARD['keys_left_y']) + len(BOARD['keys_right_y']), 4)
        button = self.model['K4'][0].val().Center()
        glass = self.model['panel'][0].val().BoundingBox()
        usb = self.model['socket'][0].val().BoundingBox()
        self.assertAlmostEqual(button.x, 0)
        self.assertLess(button.y, glass.ymin)
        self.assertLess(usb.zmax, button.z)
        self.assertLess(button.z, glass.zmax)

    def test_corner_and_side_lights(self):
        for i, (_, x, y, angle) in enumerate(BOARD['leds']):
            led = self.model[f'led{i}'][0].val()
            self.assertAlmostEqual(led.Center().x, x)
            self.assertAlmostEqual(led.Center().y, -y)
            self.assertEqual(angle, (-2,-2,-1,-1,0,0,0,0,1,1,2,2)[i]*45)
            if abs(angle) == 90:
                self.assertGreater(abs(x), 24)
                self.assertTrue(11 < y < 26)
            if abs(angle) == 45:
                self.assertTrue(18 < abs(x) < 25 and 4 < y < 11)
            self.assertEqual(x, -BOARD['leds'][11-i][1])

    def test_light_pitch_along_lens(self):
        side, corner, top = BAND['side_x'], BAND['corner_x'], BAND['top_y']
        bend = side - corner
        length = BAND['end_y'] - top - bend
        half = length + math.sqrt(2)*bend + corner
        offsets = []
        for _, x, y, angle in BOARD['leds']:
            if abs(angle) == 90:
                offset = BAND['end_y'] - y
            elif abs(angle) == 45:
                offset = length + (side-abs(x) + top+bend-y)/math.sqrt(2)
            else:
                offset = half - abs(x)
            offsets.append(offset if x < 0 else 2*half-offset)
        pitch = 2*half / len(offsets)
        for start, end in zip(offsets, offsets[1:]):
            self.assertAlmostEqual(end-start, pitch, delta=0.1*pitch)
        for gap in (offsets[0], 2*half-offsets[-1]):
            self.assertAlmostEqual(gap, pitch/2, delta=0.05*pitch)

    def test_smoked_lens_is_one_piece(self):
        self.assertIn('lens', self.model.keys())
        lens = self.model['lens'][0]
        self.assertEqual(len(lens.solids().vals()), 1)
        for x in (-26, 0, 26):
            y = -16 if x else -2.75
            self.assertTrue(lens.val().isInside((x, y, T-.6)))
        self.assertFalse(lens.val().isInside((0, -16, T-.6)))

    def test_flush_shoulders(self):
        lens, frame = (self.model[k][0].val() for k in ('lens', 'frame'))
        for side in (-1, 1):
            for x, z in [(W/2-.05, T-5.45), (W/2-2, T-.05), (24.05, T-.05)]:
                self.assertTrue(lens.isInside((side*x, -25.99, z)))
                self.assertTrue(frame.isInside((side*x, -26.01, z)))

    def test_antenna_window(self):
        ant = self.model['gnss'][0].val()
        box = ant.BoundingBox()
        self.assertEqual(BOARD["gnss"][2], 18)
        self.assertAlmostEqual(box.xlen, 18.5, places=5)
        self.assertAlmostEqual(box.ylen, 18.5, places=5)
        self.assertAlmostEqual(box.zlen, 5.25, places=5)
        self.assertGreater(ant.distance(self.model['frame'][0].val()), 1)
        area = block(box.center.x, -box.center.y, T-1, 20, 20, 1).val()
        self.assertAlmostEqual(area.cut(self.model['insert'][0].val()).Volume(), 0)
        self.assertGreaterEqual(ant.distance(self.model['lens'][0].val()), 1)

    def test_rear_plug_clearance(self):
        rear = parts(plugged=True)
        self.assertNotIn('usb_access', rear)
        plug = rear['plug_envelope'][0].val()
        socket = rear['socket'][0].val()
        self.assertGreaterEqual(socket.distance(rear['cell'][0].val()), 6.4)
        self.assertAlmostEqual(plug.distance(block(0, 97, -28, 24, 72, 26).val()), 2)
        self.assertGreater(plug.intersect(block(0, 97, -28, 30, 72, 26).val()).Volume(), 0)

    def test_pack_and_plug(self):
        model = parts(cell=(44, 79, 9.1), plugged=True)
        check(model)
        socket = model['socket'][0].val()
        self.assertAlmostEqual(socket.distance(model['cell'][0].val()), 4.4)
        self.assertGreaterEqual(model['plug_envelope'][0].val().distance(model['back'][0].val()), .8)

    def test_mount(self):
        cover = self.model['back'][0]
        def section(z, depth, x=0, w=50):
            return cover.intersect(block(x, H/2, z, w, 50, depth)).val().BoundingBox()
        tabs = section(-4.25, 1.4)
        self.assertAlmostEqual(tabs.xlen, 28.6, places=2)
        self.assertAlmostEqual(tabs.ylen, 24.9, places=2)
        self.assertAlmostEqual(section(-2.75, .9).xlen, 24.9, places=2)
        self.assertAlmostEqual(section(-3.3, .2, 13.3, 2).ylen, 11, places=2)
        self.assertAlmostEqual(cover.val().BoundingBox().zmin, -4.65)
        for x in (-8, 8):
            self.assertFalse(cover.val().isInside((x, -H/2, -4)))

    def test_reject_wide_touch_glass(self):
        with self.assertRaisesRegex(ValueError, 'panel'):
            check(self.model | {'panel': (block(0, 68, 15, 60.16, 96.3, 4.46), '')})

    def test_battery_cannot_consume_component_clearance(self):
        with self.assertRaisesRegex(ValueError, 'cell'):
            check(self.model | {'cell': (block(0, H/2, 2.2, 44, 75, 9.2), '')})

    def test_antenna_under_glass(self):
        patch, color = self.model['gnss']
        with self.assertRaisesRegex(ValueError, 'gnss / panel'):
            check(self.model | {'gnss': (patch.translate((0, -3, 0)), color)})


if __name__ == '__main__':
    unittest.main()
