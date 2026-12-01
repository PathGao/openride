"""Convention check (not a behaviour test): the pin tables firmware reads in docs/PROTOTYPE.md say what gen.py wires.

    python check_docs.py        (build.sh runs it with KiCad's python, after test_gen)

3.1: every PA row's first word in 「功能」 is gen.PA's net; 3.2: every TCA9535 port; 3.4: every screen socket pin.
"""
import os
import re
import sys

sys.dont_write_bytecode = True  # no __pycache__ in the source tree
import gen  # noqa: E402

DOC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "docs", "PROTOTYPE.md")


def section(text, head):
    m = re.search(rf"^### {re.escape(head)}\b.*?$(.*?)(?=^##)", text, re.M | re.S)
    assert m, f"PROTOTYPE has no section {head}"
    return m[1]


def rows(sec, key):
    """{first cell: first word of the second cell} for table rows whose first cell matches `key`."""
    out = {}
    for m in re.finditer(r"^\|\s*([^|]+?)\s*\|\s*([^|]+?)\s*\|", sec, re.M):
        if re.fullmatch(key, m[1]):
            assert m[1] not in out, f"{m[1]} listed twice"
            out[m[1]] = m[2].split()[0]
    return out


def main():
    text = open(DOC, encoding="utf-8").read()
    bad = []
    pa = rows(section(text, "3.1"), r"PA\d\d")
    want = {f"PA{k:02d}": v for k, v in gen.PA.items()}
    bad += [f"3.1 {k}: doc {pa.get(k)}, gen.py {v}" for k, v in want.items() if pa.get(k) != v]
    bad += [f"3.1 {k}: in the doc, not in gen.py" for k in pa.keys() - want.keys()]
    tca = rows(section(text, "3.2"), r"P[01][0-7]")
    want = {k: v for k, v in gen.TCA.items() if re.fullmatch(r"P[01][0-7]", k)}
    bad += [f"3.2 {k}: doc {tca.get(k)}, gen.py {v}" for k, v in want.items() if tca.get(k) != v]
    sock = rows(section(text, "3.4"), r"\d+")
    want = {str(k): v for k, v in gen.SOCKET.items()}
    bad += [f"3.4 pin {k}: doc {sock.get(k)}, gen.py {v}" for k, v in want.items() if sock.get(k) != v]
    bad += [f"3.4 pin {k}: in the doc, not in gen.py" for k in sock.keys() - want.keys()]
    for b in bad:
        print(b)
    print(f"PROTOTYPE 3.1/3.2/3.4 vs gen.py: {len(bad)} differences")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
