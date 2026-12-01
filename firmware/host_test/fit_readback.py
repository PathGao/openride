"""Read the FIT files written by test_fit with fitdecode (an independent parser) and compare with *.expect.

Usage: python -I fit_readback.py <dir with ride.fit, recovered.fit and their .expect files>
"""
import math
import os
import sys

import fitdecode

failures = []


def check(cond, what):
    if not cond:
        failures.append(what)


def read(path):
    msgs = {}
    with fitdecode.FitReader(path, check_crc=fitdecode.CrcCheck.RAISE) as r:
        for fr in r:
            if isinstance(fr, fitdecode.FitDataMessage):
                msgs.setdefault(fr.name, []).append({f.name: f.value for f in fr.fields})
    return msgs


def expect(path):
    with open(path) as f:
        return {k: float(v) for k, v in (line.strip().split("=") for line in f if "=" in line)}


def common(name, m, e):
    check(m["file_id"][0]["type"] == "activity", f"{name}: file type")
    recs = m["record"]
    check(len(recs) == e["records"], f"{name}: {len(recs)} records, want {e['records']:.0f}")
    check(len(m["lap"]) == e["laps"], f"{name}: {len(m['lap'])} laps")
    s = m["session"][0]
    check(s["sport"] == "cycling", f"{name}: sport")
    check(abs(s["total_distance"] - e["distance_m"]) < 0.01, f"{name}: distance {s['total_distance']}")
    check(abs(s["total_timer_time"] - e["timer_s"]) < 0.01, f"{name}: timer {s['total_timer_time']}")
    check(s["threshold_power"] == e["ftp"], f"{name}: ftp")
    check(len(m["activity"]) == 1, f"{name}: activity")
    # first 5 s: no fix -> no coordinates, no speed; position_source 0 (none)
    check(recs[0]["position_lat"] is None and recs[0]["speed"] is None, f"{name}: no-fix record has no position")
    check(recs[0]["position_source"] == 0 and recs[5]["position_source"] == 2, f"{name}: position_source")
    lat = recs[5]["position_lat"] * 180 / 2**31
    check(abs(lat - 30.25) < 1e-6, f"{name}: lat {lat}")
    check(recs[5]["speed"] == 8.0 and recs[5]["heart_rate"] == 125 and recs[5]["power"] == 200, f"{name}: record values")
    check(s["max_speed"] == 8.0, f"{name}: max speed {s['max_speed']}")


ride = read(os.path.join(sys.argv[1], "ride.fit"))
e = expect(os.path.join(sys.argv[1], "ride.expect"))
common("ride", ride, e)
s = ride["session"][0]
check(s["normalized_power"] == e["np"], f"ride: NP {s['normalized_power']}")
check(math.isclose(s["intensity_factor"], e["if"], abs_tol=0.001), f"ride: IF {s['intensity_factor']}")
check(math.isclose(s["training_stress_score"], e["tss"], abs_tol=0.1), f"ride: TSS {s['training_stress_score']}")
recs = ride["record"]
check(recs[7].get("altitude") is None, f"ride: altitude below -500 m is invalid, got {recs[7].get('altitude')}")
check(math.isclose(recs[6]["altitude"], 12.4, abs_tol=0.2), f"ride: altitude {recs[6]['altitude']}")
check("com.example.coach/wbal" not in recs[99], "ride: plugin field absent before it appeared")
check(recs[100].get("com.example.coach/wbal") == 19900.0, "ride: plugin field value")
events = [(x["event"], x["event_type"]) for x in ride["event"]]
check(events == [("timer", "start"), ("timer", "stop_all"), ("timer", "start"), ("timer", "stop_all")], f"ride: events {events}")

rec = read(os.path.join(sys.argv[1], "recovered.fit"))
common("recovered", rec, expect(os.path.join(sys.argv[1], "recovered.expect")))

for f in failures:
    print("FAIL", f)
print(f"fit_readback: {len(failures)} failures")
sys.exit(1 if failures else 0)
