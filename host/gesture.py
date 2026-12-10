#!/usr/bin/env python3
"""
gesture.py: play scripted multi-finger gestures into a QEMU virtio-multitouch
device over QMP. Use it to test a touch UI in a QNX guest without a real
touchscreen, by hand or from CI.

    host/gesture.py --qmp /tmp/tactile-qmp.sock tap 0.5 0.5
    host/gesture.py --qmp /tmp/tactile-qmp.sock pinch --from 0.3 --to 0.1
    host/gesture.py --qmp /tmp/tactile-qmp.sock fingers 10
    host/gesture.py pinch --save pinch.json     # write a gesture as a script
    host/gesture.py --play pinch.json --repeat 100   # replay a script (soak test)
    host/gesture.py --unit          # check the event encoding, no QEMU
    host/gesture.py --self-test     # start QEMU, send every gesture, check replies

Coordinates are fractions of the touch surface (0.0 to 1.0). QEMU's
multitouch surface is 0..32767 on both axes.

How QMP maps to the guest (QEMU hw/input/virtio-input-hid.c): an mtt
"begin"/"update"/"end" event becomes ABS_MT_SLOT + ABS_MT_TRACKING_ID, a
"data" event becomes ABS_MT_POSITION_X/Y for whatever slot was selected last,
and every input-send-event call ends with one SYN_REPORT. So one call is one
frame, and every finger's position must follow its own begin/update.
"""
import argparse
import json
import math
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

ABS_MAX = 0x7FFF
SCRIPTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gestures")


def to_abs(f):
    """Fraction of the surface to device units, clamped."""
    return max(0, min(ABS_MAX, int(round(f * ABS_MAX))))


# ---- frames -----------------------------------------------------------------
# A frame is a list of (action, slot, x, y) with action in begin/move/end.
# encode() turns one frame into the QMP event list for one input-send-event.

def encode(frame, ids):
    """ids maps slot -> tracking id; begin allocates, end frees."""
    events = []
    for action, slot, x, y in frame:
        if action == "begin":
            ids[slot] = ids.get("_next", 0)
            ids["_next"] = ids[slot] + 1
            kind, tid = "begin", ids[slot]
        elif action == "move":
            kind, tid = "update", ids[slot]
        elif action == "end":
            kind, tid = "end", -1
            ids.pop(slot, None)
        else:
            raise ValueError(action)
        events.append(mtt(kind, slot, tid))
        if action != "end":
            events.append(mtt("data", slot, tid, "x", to_abs(x)))
            events.append(mtt("data", slot, tid, "y", to_abs(y)))
    return events


def mtt(kind, slot, tid, axis="x", value=0):
    # QMP requires all five fields even where QEMU ignores them.
    return {"type": "mtt", "data": {"type": kind, "slot": slot,
                                    "tracking-id": tid, "axis": axis, "value": value}}


def lerp(a, b, t):
    return a + (b - a) * t


def tap(x, y):
    return [[("begin", 0, x, y)], [("end", 0, x, y)]]


def swipe(x0, y0, x1, y1, fingers=1, steps=20, gap=0.06):
    """Fingers side by side, gap apart, moving together."""
    offs = [(i - (fingers - 1) / 2) * gap for i in range(fingers)]
    frames = [[("begin", i, x0 + o, y0) for i, o in enumerate(offs)]]
    for s in range(1, steps + 1):
        t = s / steps
        frames.append([("move", i, lerp(x0, x1, t) + o, lerp(y0, y1, t))
                       for i, o in enumerate(offs)])
    frames.append([("end", i, x1 + o, y1) for i, o in enumerate(offs)])
    return frames


def pinch(cx=0.5, cy=0.5, r0=0.3, r1=0.1, steps=20, angle=0.0):
    """Two fingers on opposite sides of (cx, cy), radius r0 to r1."""
    def pts(r):
        dx, dy = r * math.cos(angle), r * math.sin(angle)
        return (cx - dx, cy - dy), (cx + dx, cy + dy)
    (ax, ay), (bx, by) = pts(r0)
    frames = [[("begin", 0, ax, ay), ("begin", 1, bx, by)]]
    for s in range(1, steps + 1):
        (ax, ay), (bx, by) = pts(lerp(r0, r1, s / steps))
        frames.append([("move", 0, ax, ay), ("move", 1, bx, by)])
    frames.append([("end", 0, ax, ay), ("end", 1, bx, by)])
    return frames


def rotate(cx=0.5, cy=0.5, r=0.2, degrees=90, steps=20):
    frames = []
    for s in range(steps + 1):
        a = math.radians(degrees * s / steps)
        p = [(cx - r * math.cos(a), cy - r * math.sin(a)),
             (cx + r * math.cos(a), cy + r * math.sin(a))]
        act = "begin" if s == 0 else "move"
        frames.append([(act, i, x, y) for i, (x, y) in enumerate(p)])
    frames.append([("end", i, x, y) for i, (x, y) in enumerate(p)])
    return frames


def fingers(n=10, hold=5):
    """n fingers down in a row, held still for `hold` frames, then lifted."""
    pts = [(0.1 + 0.8 * i / max(1, n - 1), 0.5 + 0.1 * math.sin(i)) for i in range(n)]
    frames = [[("begin", i, x, y) for i, (x, y) in enumerate(pts)]]
    for h in range(hold):
        frames.append([("move", i, x, y + 0.002 * (h + 1)) for i, (x, y) in enumerate(pts)])
    frames.append([("end", i, x, y) for i, (x, y) in enumerate(pts)])
    return frames


def circle(cx=0.5, cy=0.5, r=0.3, steps=48):
    frames = []
    for s in range(steps + 1):
        a = 2 * math.pi * s / steps
        frames.append([("begin" if s == 0 else "move", 0, cx + r * math.cos(a), cy + r * math.sin(a))])
    frames.append([("end", 0, cx + r, cy)])
    return frames


GESTURES = {
    "tap": lambda a: tap(a.x, a.y),
    "swipe": lambda a: swipe(a.x, a.y, a.x2, a.y2, a.fingers, a.steps),
    "pinch": lambda a: pinch(a.x, a.y, a.r_from, a.r_to, a.steps),
    "rotate": lambda a: rotate(a.x, a.y, a.r_from, a.degrees, a.steps),
    "fingers": lambda a: fingers(a.count),
    "circle": lambda a: circle(a.x, a.y, a.r_from, a.steps),
}


# ---- scripts ----------------------------------------------------------------
# A script is JSON that a person or a UI test can write by hand:
#   {"interval": 0.016, "frames": [{"0": [0.2, 0.5]}, {"0": [0.3, 0.5], "1": [0.7, 0.5]}, {}]}
# Each frame lists the fingers that are down, slot -> [x, y]. A finger that
# appears is put down, one that stays is moved, one that is gone is lifted.

# An optional "times" list gives each frame's time in milliseconds from the
# start, as tactile-verify -o records it; playback then keeps the original
# rhythm instead of a fixed interval.

def from_script(doc, timed=False):
    """Script frames -> (action, slot, x, y) frames. Lifts whatever is left at the end.
    With timed=True, also returns the pause after each frame in seconds (or None)."""
    frames, down, at = [], {}, []
    times = doc.get("times")
    if times is not None and (len(times) != len(doc["frames"]) or
                              any(b < a for a, b in zip(times, times[1:]))):
        raise ValueError("times must have one rising entry per frame")
    for n, entry in enumerate(list(doc["frames"]) + [{}]):
        now = {}
        for key, pos in entry.items():
            slot = int(key)
            if not 0 <= slot < 10 or len(pos) != 2:
                raise ValueError(f"frame {n}: slot must be 0..9 with [x, y], got {key}: {pos}")
            now[slot] = (float(pos[0]), float(pos[1]))
        frame = [("end", s, *down[s]) for s in sorted(down) if s not in now]
        frame += [("move" if s in down else "begin", s, x, y) for s, (x, y) in sorted(now.items())]
        if frame:
            frames.append(frame)
            at.append(times[min(n, len(times) - 1)] if times else 0)
        down = now
    if not timed:
        return frames
    if not times:
        return frames, None
    step = float(doc.get("interval", 0.016))
    return frames, [min(5.0, (b - a) / 1000) for a, b in zip(at, at[1:])] + [step]


def to_script(frames, interval=0.016):
    """The inverse of from_script, for --save."""
    out, down = [], {}
    for frame in frames:
        for action, slot, x, y in frame:
            if action == "end":
                down.pop(slot, None)
            else:
                down[slot] = [round(x, 5), round(y, 5)]
        out.append({str(s): p for s, p in sorted(down.items())})
    return {"interval": interval, "frames": out}


# ---- QMP --------------------------------------------------------------------

class QMP:
    def __init__(self, path, timeout=10.0):
        deadline = time.monotonic() + timeout
        while True:
            try:
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.connect(path)
                break
            except OSError:
                self.sock.close()
                if time.monotonic() > deadline:
                    raise
                time.sleep(0.1)
        self.sock.settimeout(timeout)
        self.buf = b""
        self._read()                                # greeting
        self.cmd("qmp_capabilities")

    def _read(self):
        while b"\n" not in self.buf:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("QMP socket closed")
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return json.loads(line)

    def cmd(self, name, **args):
        msg = {"execute": name}
        if args:
            msg["arguments"] = args
        self.sock.sendall(json.dumps(msg).encode() + b"\n")
        while True:
            r = self._read()
            if "return" in r:
                return r["return"]
            if "error" in r:
                raise RuntimeError(f"{name}: {r['error'].get('desc')}")
            # anything else is an asynchronous event: skip it

    def play(self, frames, interval=0.016, device=None):
        """interval: seconds after every frame, or a list with one pause per frame."""
        ids = {}
        for n, frame in enumerate(frames):
            args = {"events": encode(frame, ids)}
            if device:
                args["device"] = device
            self.cmd("input-send-event", **args)
            time.sleep(interval[n] if isinstance(interval, list) else interval)
        return len(frames)


# ---- checks -----------------------------------------------------------------

def unit():
    """Encoding checks that need no QEMU."""
    ids = {}
    ev = encode([("begin", 0, 0.0, 1.0)], ids)
    assert [e["data"]["type"] for e in ev] == ["begin", "data", "data"]
    assert ev[1]["data"]["value"] == 0 and ev[2]["data"]["value"] == ABS_MAX
    assert ev[0]["data"]["tracking-id"] == 0
    # a move re-selects its slot first, so its data lands in the right slot
    ev = encode([("move", 0, 0.5, 0.5)], ids)
    assert ev[0]["data"]["type"] == "update" and ev[0]["data"]["slot"] == 0
    ev = encode([("end", 0, 0, 0)], ids)
    assert len(ev) == 1 and ev[0]["data"]["tracking-id"] == -1
    # a new touch gets a fresh tracking id, like real hardware
    ev = encode([("begin", 0, 0.1, 0.1)], ids)
    assert ev[0]["data"]["tracking-id"] == 1
    assert to_abs(-1) == 0 and to_abs(2) == ABS_MAX

    for name, frames in [("tap", tap(0.5, 0.5)), ("swipe", swipe(0.1, 0.5, 0.9, 0.5, 3)),
                         ("pinch", pinch()), ("rotate", rotate()), ("fingers", fingers(10)),
                         ("circle", circle())]:
        down = set()
        for f in frames:
            for act, slot, x, y in f:
                assert 0 <= slot < 10, name
                if act == "begin":
                    assert slot not in down, f"{name}: slot {slot} began twice"
                    down.add(slot)
                elif act == "move":
                    assert slot in down, f"{name}: slot {slot} moved while up"
                else:
                    down.remove(slot)
        assert not down, f"{name}: fingers left down"
    # pinch closes: first frame wider than last moving frame
    p = pinch(r0=0.3, r1=0.1)
    width = lambda f: abs(f[1][2] - f[0][2])
    assert width(p[0]) > width(p[-2])
    # scripts: fingers appear, move and disappear; whatever is left is lifted
    f = from_script({"frames": [{"0": [0.2, 0.5]}, {"0": [0.3, 0.5], "1": [0.7, 0.5]}, {"1": [0.6, 0.5]}]})
    assert [[a for a, *_ in fr] for fr in f] == [["begin"], ["move", "begin"], ["end", "move"], ["end"]]
    assert f[2][0] == ("end", 0, 0.3, 0.5)
    for bad in ({"frames": [{"10": [0, 0]}]}, {"frames": [{"0": [0]}]}):
        try:
            from_script(bad)
            raise AssertionError("bad script accepted")
        except ValueError:
            pass
    # save then play gives the same events as the original gesture
    for g in (pinch(), swipe(0.1, 0.5, 0.9, 0.5, 3), fingers(10)):
        back = from_script(to_script(g))
        assert len(back) == len(g)
        for fa, fb in zip(g, back):
            fa, fb = sorted(fa, key=lambda e: e[1]), sorted(fb, key=lambda e: e[1])
            assert [e[:2] for e in fa] == [e[:2] for e in fb]
            for ea, eb in zip(fa, fb):          # positions survive to within one device unit
                if ea[0] != "end":              # (a lift sends no position)
                    assert abs(to_abs(ea[2]) - to_abs(eb[2])) <= 1 and abs(to_abs(ea[3]) - to_abs(eb[3])) <= 1
    # recorded timing: the pause after each kept frame, long gaps capped at 5 s
    f, pauses = from_script({"frames": [{"0": [0.1, 0.1]}, {"0": [0.2, 0.1]}, {}, {"0": [0.5, 0.5]}],
                             "times": [0, 20, 50, 9000]}, timed=True)
    assert len(f) == 5 and pauses == [0.02, 0.03, 5.0, 0.0, 0.016]
    assert from_script({"frames": [{"0": [0, 0]}]}, timed=True)[1] is None
    for bad in ([0], [5, 1]):
        try:
            from_script({"frames": [{"0": [0, 0]}, {}], "times": bad})
            raise AssertionError("bad times accepted")
        except ValueError:
            pass
    for name in sorted(os.listdir(SCRIPTS)):        # the shipped examples are valid
        with open(os.path.join(SCRIPTS, name)) as fh:
            assert from_script(json.load(fh)), name
    print("gesture.py: unit checks passed")


def self_test(qemu):
    """Start QEMU with a multitouch device (no guest) and play every gesture."""
    if not shutil.which(qemu):
        print(f"self-test: {qemu} not found", file=sys.stderr)
        return 1
    tmp = tempfile.mkdtemp(prefix="tactile-")
    sock = os.path.join(tmp, "qmp.sock")
    proc = subprocess.Popen([qemu, "-machine", "q35", "-display", "none", "-nodefaults",
                             "-device", "virtio-multitouch-pci",
                             "-qmp", f"unix:{sock},server=on,wait=off"],
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    try:
        q = QMP(sock)
        total = 0
        for name, frames in [("tap", tap(0.5, 0.5)), ("swipe2", swipe(0.1, 0.5, 0.9, 0.5, 2)),
                             ("pinch", pinch()), ("rotate", rotate()),
                             ("fingers10", fingers(10)), ("circle", circle())]:
            n = q.play(frames, interval=0)
            total += n
            print(f"  {name:10s} {n:3d} frames accepted")
        for name in sorted(os.listdir(SCRIPTS)):
            with open(os.path.join(SCRIPTS, name)) as fh:
                n = q.play(from_script(json.load(fh)), interval=0)
            total += n
            print(f"  {name:10s} {n:3d} frames accepted")
        print(f"self-test: QEMU accepted all {total} frames")
        return 0
    finally:
        proc.terminate()
        proc.wait(5)
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--qmp", default="/tmp/tactile-qmp.sock", help="QMP unix socket")
    ap.add_argument("--device", help="QOM id of the multitouch device, if several")
    ap.add_argument("--interval", type=float, default=0.016, help="seconds between frames")
    ap.add_argument("--unit", action="store_true", help="run encoding checks and exit")
    ap.add_argument("--self-test", action="store_true", help="check every gesture against QEMU")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--play", metavar="FILE", help="play a JSON gesture script")
    ap.add_argument("--save", metavar="FILE", help="write the gesture as a script instead of playing it")
    ap.add_argument("--repeat", type=int, default=1, help="play it this many times")
    ap.add_argument("gesture", nargs="?", choices=sorted(GESTURES))
    ap.add_argument("x", nargs="?", type=float, default=0.5)
    ap.add_argument("y", nargs="?", type=float, default=0.5)
    ap.add_argument("--x2", type=float, default=0.9)
    ap.add_argument("--y2", type=float, default=0.5)
    ap.add_argument("--fingers", type=int, default=1)
    ap.add_argument("--count", type=int, default=10)
    ap.add_argument("--from", dest="r_from", type=float, default=0.3)
    ap.add_argument("--to", dest="r_to", type=float, default=0.1)
    ap.add_argument("--degrees", type=float, default=90)
    ap.add_argument("--steps", type=int, default=20)
    a = ap.parse_args()

    if a.unit:
        unit()
        return 0
    if a.self_test:
        return self_test(a.qemu)
    if a.play:
        with open(a.play) as fh:
            doc = json.load(fh)
        (frames, pauses), name = from_script(doc, timed=True), os.path.basename(a.play)
        a.interval = pauses or doc.get("interval", a.interval)
    elif a.gesture:
        frames, name = GESTURES[a.gesture](a), a.gesture
    else:
        ap.error("name a gesture, or use --play / --unit / --self-test")
    if a.save:
        with open(a.save, "w") as fh:
            json.dump(to_script(frames, a.interval if isinstance(a.interval, float) else 0.016), fh)
        print(f"{name}: {len(frames)} frames written to {a.save}")
        return 0
    q = QMP(a.qmp)
    n = sum(q.play(frames, a.interval, a.device) for _ in range(a.repeat))
    print(f"{name}: {n} frames sent")
    return 0


if __name__ == "__main__":
    sys.exit(main())
