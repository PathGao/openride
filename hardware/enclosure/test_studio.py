"""How the studio writes params.py: one number changes in place with its comment kept, ints stay ints, and anything
that is not a single finite top-level number is refused. A build whose sources changed under it is dropped, only
same-origin JSON may write, and a broken params.py is reported instead of breaking the state. Run: python test_studio.py"""
import http.client
import json
import os
import tempfile
import threading

import studio as S

TEXT = 'C = dict(a=1)\nWALL = 2.5               # side walls\nN = 3\nNEG = -1.0\nPAIR = (1.0, 2.0)\nX = C["a"]\n'


def test_number_changes_in_place():
    assert S.with_param(TEXT, "WALL", "3") == TEXT.replace("WALL = 2.5 ", "WALL = 3.0 ")


def test_int_stays_int_and_negative_is_a_number():
    assert "N = 4\n" in S.with_param(TEXT, "N", 4.0)
    assert "NEG = -2.5\n" in S.with_param(TEXT, "NEG", -2.5)


def test_not_a_single_number_is_refused():
    for name, value in (("PAIR", 1), ("X", 1), ("C", 1), ("MISSING", 1), ("WALL", "abc"), ("WALL", "nan"), ("WALL", "inf")):
        try:
            S.with_param(TEXT, name, value)
        except ValueError:
            continue
        raise AssertionError(f"{name}={value!r} was written")


def test_build_is_dropped_when_sources_change_under_it():
    text, real = S.read(S.PARAMS), S.digest
    with tempfile.TemporaryDirectory() as d:
        S.OUT = d
        try:
            S.digest = lambda: "moved"
            assert S.build(1, text, "h") is None and not os.path.exists(os.path.join(d, "v1"))
            S.digest = lambda: "h"
            assert S.build(1, text, "h")["ok"]
        finally:
            S.digest = real


def test_only_same_origin_json_writes():
    with tempfile.TemporaryDirectory() as d:
        S.OUT = d
        srv = S.http.server.ThreadingHTTPServer(("127.0.0.1", 0), S.Handler)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        port = srv.server_address[1]
        body = json.dumps({"name": "v", "position": [0, 0, 1], "target": [0, 0, 0]})
        try:
            for headers, code in (({"Content-Type": "text/plain"}, 403),
                                  ({"Content-Type": "application/json", "Origin": "http://evil.example"}, 403),
                                  ({"Content-Type": "application/json", "Host": f"evil.example:{port}"}, 403),
                                  ({"Content-Type": "application/json", "Origin": f"http://127.0.0.1:{port}"}, 200)):
                c = http.client.HTTPConnection("127.0.0.1", port)
                c.request("POST", "/api/views", body, headers)
                assert c.getresponse().status == code, headers
        finally:
            srv.shutdown()
        assert [v["name"] for v in json.load(open(os.path.join(d, "views.json")))] == ["v"]


def test_broken_params_is_reported():
    real = S.PARAMS
    with tempfile.TemporaryDirectory() as d:
        S.PARAMS, S.OUT = os.path.join(d, "params.py"), d
        try:
            S.write(S.PARAMS, "WALL = 2.5\nFIT = (\n")
            st = S.state()
            assert st["params"] == [] and "语法错误" in st["params_error"], st["params_error"]
        finally:
            S.PARAMS = real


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
