"""Print DRC violation counts by type. Fail on any violation or unconnected item; with --placement (unrouted board),
unconnected items are expected and only the other violations fail."""
import collections, re, sys

text = open(sys.argv[1], encoding="utf-8").read()
kinds = collections.Counter(re.findall(r"^\[(\w+)\]", text, re.M))
unconnected = int((re.search(r"Found (\d+) unconnected", text) or [0, 0])[1])
print("DRC:", dict(kinds), "unconnected pads:", unconnected)
complete = re.search(r"Found \d+ DRC violations", text)  # a truncated report proves nothing
placement = "--placement" in sys.argv
kinds.pop("unconnected_items", None) if placement else None
sys.exit(1 if kinds or (unconnected and not placement) or not complete else 0)
