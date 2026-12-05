"""Outline check behaviour on plain shapes: equal outlines read zero, a shift reads its size, a see-through hole is not
an outline change, the side view stops at the back face, and only an approved reference can fail the build. Run: python test_drawing.py"""
import tempfile

import cadquery as cq
import numpy as np

import drawing as D
import enclosure as E

RECT = np.array([(-10, -5), (10, -5), (10, 5), (-10, 5)], float)


def off(shape, ref):
    return D.deviation(D.triangles([shape], "front"), ref)[0]


def test_same_outline_reads_zero():
    assert off(cq.Workplane().box(20, 10, 5).val(), RECT) < 2 * D.PX


def test_shifted_outline_reads_its_shift():
    assert abs(off(cq.Workplane().box(20, 10, 5).val(), RECT + (1.0, 0)) - 1.0) < 2 * D.PX


def test_see_through_hole_is_not_an_outline_change():
    holed = cq.Workplane().box(20, 10, 5).faces(">Z").workplane().hole(4).val()
    assert off(holed, RECT) < 2 * D.PX


def test_side_ignores_what_sits_behind_the_back_face():
    body = cq.Workplane().box(5, 20, 5, centered=(True, True, False)).val()
    pad = cq.Workplane().box(5, 10, 2, centered=(True, True, False)).translate((0, 0, -2)).val()
    ref = {"status": "draft", "anchor": [0.0, E.ACTIVE_Y], "side": (RECT[:, ::-1] * (0.5, 1) + (2.5, 0)).tolist()}
    with tempfile.TemporaryDirectory() as d:
        assert D.compare([body, pad], ref, "side", d) < 2 * D.PX


def test_only_an_approved_reference_fails():
    D.judge("draft", 5.0, "x")
    D.judge("approved", D.TOL, "x")
    for status, worst in (("approved", D.TOL + 0.01), ("aproved", 0.0)):
        try:
            D.judge(status, worst, "x")
        except SystemExit:
            continue
        raise AssertionError(f"{status} {worst} passed")


if __name__ == "__main__":
    bad = []
    for n, f in list(globals().items()):
        if n.startswith("test_"):
            try:
                f()
                print("ok", n)
            except Exception as e:  # noqa: BLE001  (report every failing check, then fail)
                bad.append(n)
                print("FAIL", n, e)
    raise SystemExit(1 if bad else 0)
