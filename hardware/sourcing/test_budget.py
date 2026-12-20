import unittest
from decimal import Decimal

from budget import cost, daytime_led, endurance, required_mah


class BudgetTest(unittest.TestCase):
    def test_minimum_pack_and_tier_apply_to_components(self):
        parts = [dict(id="A", target_cny="8", qty="3", tiers="5:2 6:1", currency="USD")]
        self.assertEqual(cost(parts, 1, Decimal(7)), (8, 70, 70, []))
        self.assertEqual(cost(parts, 2, Decimal(7)), (8, 21, 21, []))

    def test_order_multiple_rounds_up_before_tier_selection(self):
        parts = [dict(id="A", target_cny="6", qty="12", tiers="5:2 15:1", currency="USD", multiple="5")]
        self.assertEqual(cost(parts, 1, Decimal(7)), (6, 105, 105, []))
        self.assertEqual(cost(parts, 5, Decimal(7)), (6, 84, 84, []))

    def test_missing_quote_keeps_allowance_but_not_in_subtotal(self):
        parts = [dict(id="B", target_cny="11", qty="2", tiers="")]
        self.assertEqual(cost(parts, 1, Decimal(7)), (11, 0, 11, ["B"]))

    def test_continuous_high_brightness_exceeds_twenty_hour_budget(self):
        load, hours, limit = endurance(3520, 100, 140)
        self.assertLess(load, limit)
        self.assertGreater(hours, 20)
        self.assertLess(endurance(3520, 200, 140)[1], 20)
        self.assertLess(endurance(3520, 100, 240)[1], 20)

    def test_high_mode_replaces_base_instead_of_adding_to_it(self):
        self.assertEqual(daytime_led(100, None, 0), 100)
        self.assertEqual(daytime_led(100, 600, 0), 100)
        self.assertEqual(daytime_led(100, 600, 2.5), 112.5)
        self.assertEqual(daytime_led(100, 600, 100), 600)

    def test_invalid_high_mode(self):
        for duty in (-1, 101, float("nan")):
            with self.assertRaises(ValueError):
                daytime_led(100, 600, duty)
        with self.assertRaises(ValueError):
            daytime_led(100, 99, 10)
        with self.assertRaises(ValueError):
            daytime_led(100, None, 10)

    def test_capacity_rounds_up_to_meet_twenty_hours(self):
        self.assertEqual(required_mah(629), 4000)
        self.assertEqual(required_mah(530), 3371)
        led = daytime_led(100, 600, 10)
        for backlight, expected in [(140, 580), (250, 690)]:
            load, hours, _ = endurance(3520, led, backlight)
            self.assertEqual(load, expected)
            self.assertLess(hours, 20)
            capacity = required_mah(load)
            self.assertGreaterEqual(endurance(capacity, led, backlight)[1], 20)
            self.assertLess(endurance(capacity - 1, led, backlight)[1], 20)
