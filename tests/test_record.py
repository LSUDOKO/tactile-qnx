#!/usr/bin/env python3
"""
Host test for recording: feed tools/tactile-verify a file of mtouch events
(the layout of mtouch_event_t in tests/qnx-shim), let it write a gesture
script, and check that host/gesture.py turns the script back into the same
touches.

    python3 tests/test_record.py build/host/tactile-verify
"""
import json
import os
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "host"))
import gesture  # noqa: E402

TOUCH, MOVE, RELEASE = 100, 101, 102


def event(kind, timestamp, contact, x, y):
    # event_type, pad, timestamp, seq_id, contact_id, x, y, then six unused fields
    return struct.pack("<i4xQIIii6I", kind, timestamp, 0, contact, x, y, 0, 0, 0, 0, 0, 0)


def main(verify):
    tmp = tempfile.mkdtemp(prefix="tactile-rec-")
    events, script = os.path.join(tmp, "events.bin"), os.path.join(tmp, "session.json")
    with open(events, "wb") as f:
        f.write(event(TOUCH, 1000, 5, 100, 200))        # frame 1: finger A down
        f.write(event(MOVE, 1016, 5, 110, 200))         # frame 2: A moves, B down
        f.write(event(TOUCH, 1016, 9, 1279, 799))
        f.write(event(RELEASE, 1032, 5, 110, 200))      # frame 3: A up
        f.write(event(RELEASE, 1048, 9, 1279, 799))     # frame 4: B up
    r = subprocess.run([verify, "-f", events, "-t", "0.2", "-q", "-o", script, "-s", "1280x800"],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    assert "gesture: fingers=2 moves=1" in r.stdout and "recorded: 4 frames" in r.stdout, r.stdout

    with open(script) as f:
        doc = json.load(f)
    fr = doc["frames"]
    assert len(fr) == 4 and len(doc["times"]) == 4 and doc["times"][0] == 0
    assert fr[0] == {"0": [round(100 / 1279, 5), round(200 / 799, 5)]}
    assert set(fr[1]) == {"0", "1"} and fr[1]["1"] == [1.0, 1.0]     # contact ids became slots 0 and 1
    assert fr[2] == {"1": [1.0, 1.0]} and fr[3] == {}

    frames, pauses = gesture.from_script(doc, timed=True)
    assert [[a for a, *_ in f] for f in frames] == [["begin"], ["move", "begin"], ["end", "move"], ["end"]]
    assert len(pauses) == 4

    # without -s the recorder refuses, and writes nothing
    r = subprocess.run([verify, "-f", events, "-t", "0.1", "-o", os.path.join(tmp, "x.json")],
                       capture_output=True, text=True)
    assert r.returncode == 2 and "needs -s" in r.stderr and not os.path.exists(os.path.join(tmp, "x.json"))
    print("test_record: all checks passed (4 frames recorded, replayed as 2 fingers)")


if __name__ == "__main__":
    main(sys.argv[1])
