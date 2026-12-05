"""Enclosure studio: OPENRIDE_CASE=28|35 bash studio.sh [PORT] -> http://127.0.0.1:PORT (default 8765).
bash studio.sh diff A B [PART]: agentcad diff of one part (default front_shell) between versions A and B.

One process keeps CadQuery loaded and rebuilds whenever params.py, enclosure.py, board.py or a board PCB changes
(a few seconds instead of a fresh 10 s import). Each build is a version in out/studio/<case>/v<N>/: assembly.glb for
the page, one STEP per part for diffing (agentcad diff), the params.py it was built from and meta.json. The fit
checks (test_fit.py) then run in a child process; their result is kept only if the sources did not change meanwhile.

The page (studio/index.html) edits single numbers in params.py, rolls params.py back to a version, and stores pins
(a point on a part with a note) and named camera views in pins.json and views.json, which the agent reads.
params.py stays the only source: the page writes numbers into it, never its own copy.
"""
import ast
import hashlib
import http.server
import importlib
import json
import math
import os
import shutil
import subprocess
import sys
import threading
import time
import traceback
import urllib.parse

import cadquery as cq

import board
import enclosure as E
import params

HERE = os.path.dirname(os.path.abspath(__file__))
PAGE = os.path.join(HERE, "studio")
OUT = os.path.join(HERE, "out", "studio", E.CASE)
PARAMS = os.path.join(HERE, "params.py")
SOURCES = [PARAMS, os.path.join(HERE, "enclosure.py"), os.path.join(HERE, "board.py")]
LOCK = threading.Lock()          # guards STATE and the json files; the builder is the only writer of versions
PARAMS_LOCK = threading.Lock()   # one read-modify-write of params.py at a time (page edits, rollback)
STATE = {"phase": "idle"}        # idle | building | fitting
WAKE = threading.Event()


def sources():
    pcbs = [os.path.normpath(os.path.join(HERE, p)) for p in (params.BOARD_PCB, params.ADAPTER_PCB[E.CASE])]
    return SOURCES + pcbs


def digest():
    h = hashlib.sha256()
    for p in sources():
        with open(p, "rb") as f:
            h.update(f.read())
    return h.hexdigest()[:16]


# ---------------------------------------------------------------- params.py as data
def scalars(text):
    """Top-level NAME = number lines: {name: (value, line, col0, col1, comment)}."""
    out = {}
    lines = text.splitlines()
    for node in ast.parse(text).body:
        if not (isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name)):
            continue
        v = node.value
        neg = isinstance(v, ast.UnaryOp) and isinstance(v.op, ast.USub)
        c = v.operand if neg else v
        if not (isinstance(c, ast.Constant) and type(c.value) in (int, float)) or node.lineno != node.end_lineno:
            continue
        line = lines[node.lineno - 1]
        comment = line.split("#", 1)[1].strip() if "#" in line[v.end_col_offset:] else ""
        out[node.targets[0].id] = (-c.value if neg else c.value, node.lineno, v.col_offset, v.end_col_offset, comment)
    return out


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def write(path, text):
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="") as f:
        f.write(text)
    os.replace(tmp, path)   # readers (the builder, state()) see the old file or the new one, never half of it


def with_param(text, name, value):
    """params.py text with one number replaced in place; the rest of the line (its comment) stays."""
    s = scalars(text)
    if name not in s:
        raise ValueError(f"{name} is not a single number in params.py")
    old, ln, c0, c1, _ = s[name]
    if not math.isfinite(float(value)):
        raise ValueError(f"{name}: {value} is not a finite number")
    new = int(value) if isinstance(old, int) and float(value).is_integer() else float(value)
    lines = text.splitlines(keepends=True)
    lines[ln - 1] = lines[ln - 1][:c0] + repr(new) + lines[ln - 1][c1:]
    return "".join(lines)


def set_param(name, value):
    with PARAMS_LOCK:
        write(PARAMS, with_param(read(PARAMS), name, value))


# ---------------------------------------------------------------- versions
def versions():
    if not os.path.isdir(OUT):
        return []
    out = []
    for d in os.listdir(OUT):
        m = os.path.join(OUT, d, "meta.json")
        if d.startswith("v") and d[1:].isdigit() and os.path.exists(m):
            out.append(json.loads(read(m)))
    return sorted(out, key=lambda v: v["n"])


def save_meta(meta):
    write(os.path.join(OUT, f"v{meta['n']}", "meta.json"), json.dumps(meta, ensure_ascii=False, indent=1))


def numbers(text):
    try:
        return {k: v[0] for k, v in scalars(text).items()}
    except SyntaxError:
        return {}


def build(n, text, h):
    """Rebuild every part into v<n> from sources whose params.py is text and whose digest is h. Returns meta (ok or
    with the error), or None when the sources changed during the build: that build matches no source, so it is
    dropped and the builder starts over."""
    d = os.path.join(OUT, f"v{n}")
    os.makedirs(d, exist_ok=True)
    write(os.path.join(d, "params.py"), text)
    vs = versions()
    prev = numbers(read(os.path.join(OUT, f"v{vs[-1]['n']}", "params.py"))) if vs else {}
    meta = {"n": n, "time": time.strftime("%Y-%m-%d %H:%M:%S"), "hash": h, "ok": False, "error": None,
            "changed": {k: [prev.get(k), v] for k, v in numbers(text).items() if prev and prev.get(k) != v}, "fit": None}
    t = time.time()
    try:
        for m in (params, board, E):
            importlib.reload(m)
        p = E.parts()
        E.write_glb(E.placed(p), os.path.join(d, "assembly.glb"))
        for name, s in p.items():
            cq.exporters.export(s, os.path.join(d, name + ".step"))
        w, hh, th = E.size()
        meta.update(ok=True, size=[round(w, 2), round(hh, 2), round(th, 2)])
    except Exception:  # noqa: BLE001  (a bad edit is a failed version, not a dead studio)
        meta["error"] = traceback.format_exc(limit=3)
    if digest() != h or read(PARAMS) != text:
        shutil.rmtree(d, ignore_errors=True)
        return None
    meta["seconds"] = round(time.time() - t, 1)
    save_meta(meta)
    return meta


def fit(meta):
    """Run test_fit.py on the current sources; keep the result only if they still match the version's hash."""
    r = subprocess.run([sys.executable, "test_fit.py"], cwd=HERE, capture_output=True, text=True, encoding="utf-8",
                       errors="replace", env={**os.environ, "OPENRIDE_CASE": E.CASE})
    failed = [ln[5:] for ln in r.stdout.splitlines() if ln.startswith("FAIL ")]
    meta["fit"] = "stale" if digest() != meta["hash"] else {"failed": failed, "passed": r.returncode == 0}
    save_meta(meta)


def step():
    """One look at the sources: build a new version if they changed, else finish a version's unfinished fit check."""
    text = read(PARAMS)
    h = digest()
    vs = versions()
    if not vs or vs[-1]["hash"] != h:
        with LOCK:
            STATE["phase"] = "building"
        meta = build((vs[-1]["n"] + 1) if vs else 1, text, h)
    elif vs[-1]["ok"] and vs[-1]["fit"] is None:   # the studio stopped during this version's fit check
        meta = vs[-1]
    else:
        return False
    if meta and meta["ok"]:
        with LOCK:
            STATE["phase"] = "fitting"
        fit(meta)
    return True


def builder():
    while True:
        try:
            busy = step()
        except Exception:  # noqa: BLE001  (a missing PCB or a half-saved file must not end the builder)
            traceback.print_exc()
            busy = False
        with LOCK:
            STATE["phase"] = "idle"
        if busy:
            continue          # sources may have changed meanwhile: look again before sleeping
        WAKE.wait(1.0)        # poll the files once a second; a page edit wakes it at once
        WAKE.clear()


# ---------------------------------------------------------------- pins and views
def store(name):
    return os.path.join(OUT, name)


def load(name):
    p = store(name)
    return json.loads(read(p)) if os.path.exists(p) else []


def add_pin(body):
    with LOCK:
        pins = load("pins.json")
        pin = {"id": f"P{max((int(p['id'][1:]) for p in pins), default=0) + 1}", "status": "open", "time": time.strftime("%Y-%m-%d %H:%M:%S"),
               **{k: body[k] for k in ("version", "part", "point", "normal", "camera", "text")}}
        pins.append(pin)
        write(store("pins.json"), json.dumps(pins, ensure_ascii=False, indent=1))
    return pin


def resolve_pin(pid):
    with LOCK:
        pins = load("pins.json")
        for p in pins:
            if p["id"] == pid:
                p["status"] = "resolved"
        write(store("pins.json"), json.dumps(pins, ensure_ascii=False, indent=1))


def save_view(body):
    with LOCK:
        views = [v for v in load("views.json") if v["name"] != body["name"]]
        views.append({k: body[k] for k in ("name", "position", "target")})
        write(store("views.json"), json.dumps(views, ensure_ascii=False, indent=1))


def state():
    try:
        s, perr = scalars(read(PARAMS)), None
    except SyntaxError as e:
        s, perr = {}, f"params.py 第 {e.lineno} 行语法错误：{e.msg}"
    with LOCK:
        st = dict(STATE)
    return {"case": E.CASE, "name": E.C["name"], **st, "versions": versions(), "params_error": perr,
            "params": [{"name": k, "value": v[0], "comment": v[4]} for k, v in s.items()],
            "pins": load("pins.json"), "views": load("views.json")}


# ---------------------------------------------------------------- http
class Handler(http.server.BaseHTTPRequestHandler):
    def send(self, code, body, kind="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def file(self, root, rel):
        p = os.path.realpath(os.path.join(root, rel))
        if not p.startswith(os.path.realpath(root) + os.sep) or not os.path.isfile(p):
            return self.send(404, {"error": "not found"})
        kind = {".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css",
                ".glb": "model/gltf-binary", ".json": "application/json"}.get(os.path.splitext(p)[1], "application/octet-stream")
        with open(p, "rb") as f:
            self.send(200, f.read(), kind)

    def do_GET(self):  # noqa: N802
        path = urllib.parse.urlparse(self.path).path
        if path == "/":
            return self.file(PAGE, "index.html")
        if path == "/api/state":
            return self.send(200, state())
        if path.startswith("/v/"):   # /v/<n>/<file>
            return self.file(OUT, "v" + path[3:])
        return self.file(PAGE, path.lstrip("/"))

    def do_POST(self):  # noqa: N802
        path = urllib.parse.urlparse(self.path).path
        host = self.headers.get("Host", "")
        origin = self.headers.get("Origin")
        # Only this page may write: another site cannot send JSON here without a preflight, which is never answered,
        # and a rebound DNS name fails the host check.
        if (self.headers.get("Content-Type", "").split(";")[0] != "application/json"
                or host.rsplit(":", 1)[0] not in ("127.0.0.1", "localhost") or (origin and origin != f"http://{host}")):
            return self.send(403, {"error": "same-origin JSON only"})
        try:
            body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
            if path == "/api/params":
                set_param(body["name"], body["value"])
            elif path == "/api/rollback":
                src = os.path.join(OUT, f"v{int(body['n'])}", "params.py")
                if not os.path.exists(src):
                    raise ValueError(f"no version {body['n']}")
                with PARAMS_LOCK:
                    write(PARAMS, read(src))
            elif path == "/api/pins":
                return self.send(200, add_pin(body))
            elif path.startswith("/api/pins/") and path.endswith("/resolve"):
                resolve_pin(path.split("/")[3])
            elif path == "/api/views":
                save_view(body)
            else:
                return self.send(404, {"error": "not found"})
        except (KeyError, ValueError, TypeError) as e:
            return self.send(400, {"error": str(e)})
        WAKE.set()
        self.send(200, {"ok": True})

    def log_message(self, *a):
        pass


def diff(a, b, part="front_shell"):
    """Volume and silhouette diff images of one part between two versions, into out/studio/<case>/diff-<part>-a-b/."""
    d = os.path.join(OUT, f"diff-{part}-{a}-{b}")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    env = {**os.environ, "PYTHONIOENCODING": "utf-8", "AGENTCAD_VIEWER_HOME": os.path.join(OUT, "agentcad-viewer")}

    def agentcad(*args):
        subprocess.run(["uvx", "--python", "3.12", "agentcad", *args], cwd=d, env=env, check=True, capture_output=True)

    agentcad("import", os.path.join(OUT, f"v{a}", part + ".step"), "--label", f"v{a}", "--init")
    agentcad("import", os.path.join(OUT, f"v{b}", part + ".step"), "--label", f"v{b}")
    try:
        agentcad("diff", "1", "2")
    finally:
        agentcad("viewer", "stop")   # import starts agentcad's viewer service; do not leave it running
    for root, _, files in os.walk(d):
        for f in files:
            if f.startswith("diff_") and f.endswith(".png"):
                print(os.path.join(root, f))


def main(port):
    os.makedirs(OUT, exist_ok=True)
    threading.Thread(target=builder, daemon=True).start()
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
    print(f"studio {E.C['name']}: http://127.0.0.1:{port}  (versions in {OUT})")
    srv.serve_forever()


if __name__ == "__main__":
    if sys.argv[1:2] == ["diff"]:
        diff(*sys.argv[2:5])
    else:
        main(int(sys.argv[1]) if len(sys.argv) > 1 else 8765)
