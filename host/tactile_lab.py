#!/usr/bin/env python3
"""
tactile_lab.py: a touch HMI regression lab for QNX 8.0 in QEMU. It replays
multi-finger touch sessions into one or more QNX guests through the Tactile
driver, then checks what QNX did with them, and writes a JUnit and a Markdown
report. A CI gate for touch UIs, with no touch hardware.

    host/tactile_lab.py tests/lab/cases/*.json --image ~/qnx-image/output --guests 2
    host/tactile_lab.py tests/lab/cases/*.json --attach /tmp/tactile-qmp.sock,2222,5900
    host/tactile_lab.py CASES --image DIR --inject invert_x=1     # a broken driver config: must FAIL
    host/tactile_lab.py CASES --image DIR --update-golden         # record the reference screenshots
    host/tactile_lab.py --unit                                    # host checks, no QEMU

A case is a gesture script (the format of host/gesture.py --play, of
tactile-verify -o recordings, and of the MCP server's save_test tool), with
optional "name", "description" and "max_mean_latency_us" keys. For each case
the lab restarts the guest's fingerpaint app (a Screen app that draws every
touch), resets the driver's statistics, plays the script over QMP, and checks:

  frames     every frame sent reached mtouch (/dev/tactile/stats "frames")
  touches    the app saw one touch per finger put down, and as many releases
  fingers    the most fingers down at once is what the script put down
  positions  every touch landed where the script put it (in display pixels)
  screen     the guest display matches the golden screenshot (ink grid)
  latency    optional: the driver's mean latency is within the case's budget

--image boots the guests itself (host/run-qemu.sh, QEMU -snapshot so they share
one image, free ports picked automatically) and stops them at the end.
--inject restarts the driver with extra mtouch options first (driver fault and
misconfiguration injection: invert_x=1, rate_us=N, fault=N, ...).
Python standard library only.
"""
import argparse
import json
import os
import re
import shlex
import socket
import subprocess
import sys
import threading
import time
import xml.etree.ElementTree as ET
import struct
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import gesture  # noqa: E402
import vncshot  # noqa: E402

GOLDEN = os.path.join(ROOT, "tests", "lab", "golden")
BG = (0x10, 0x14, 0x18)         # fingerpaint's background colour
CELL = 16                       # screen check: one ink cell is CELL x CELL pixels
POS_TOL = 6                     # positions: pixels
SCREEN_TOL = 0.02               # screen: fraction of ink cells allowed to differ
GUEST_PATH = "export PATH=/system/tactile/bin:/data/tactile/bin:$PATH;"
CONF = "/system/tactile/etc/mtouch-tactile.conf"


# ---- what a case expects ----------------------------------------------------

def load_case(path):
    with open(path) as f:
        doc = json.load(f)
    doc.setdefault("name", os.path.splitext(os.path.basename(path))[0])
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", doc["name"]):
        raise ValueError(f"{path}: bad case name {doc['name']!r}")
    gesture.from_script(doc)                    # raises on a bad script
    return doc


def expect(frames):
    """From the frames sent: the finger-down points in order, and the most fingers down at once."""
    downs, down, peak = [], set(), 0
    for frame in frames:
        for action, slot, x, y in frame:
            if action == "begin":
                downs.append((x, y))
                down.add(slot)
            elif action == "end":
                down.discard(slot)
        peak = max(peak, len(down))
    return downs, peak


# ---- what the guest did -----------------------------------------------------

LOG_LINE = re.compile(r"^(touch|move|release)\s+id (\d+) at (-?\d+),(-?\d+)")


def parse_app_log(text):
    """fingerpaint -v output -> touches [(id, x, y)], releases, moves, peak fingers down."""
    touches, releases, moves, down, peak = [], 0, 0, set(), 0
    for line in text.splitlines():
        m = LOG_LINE.match(line)
        if not m:
            continue
        kind, tid, x, y = m.group(1), int(m.group(2)), int(m.group(3)), int(m.group(4))
        if kind == "touch":
            touches.append((tid, x, y))
            down.add(tid)
            peak = max(peak, len(down))
        elif kind == "move":
            moves += 1
        else:
            releases += 1
            down.discard(tid)
    return {"touches": touches, "releases": releases, "moves": moves, "peak": peak}


def parse_stats(text):
    """/dev/tactile/stats -> {'frames': int, 'mean_us': float or None}."""
    out = {"frames": None, "mean_us": None}
    m = re.search(r"^frames\s+(\d+)", text, re.M)
    if m:
        out["frames"] = int(m.group(1))
    m = re.search(r"^latency_us\s+mean ([\d.]+)", text, re.M)
    if m:
        out["mean_us"] = float(m.group(1))
    return out


def match_positions(want, got, width, height, tol=POS_TOL):
    """want: fractions of the surface; got: display pixels. Each wanted point
    takes the nearest unused touch. Returns (worst distance in px, misses)."""
    free = list(got)
    worst, misses = 0.0, 0
    for fx, fy in want:
        px, py = fx * width, fy * height
        if not free:
            misses += 1
            continue
        d, i = min((((x - px) ** 2 + (y - py) ** 2) ** 0.5, i) for i, (x, y) in enumerate(free))
        free.pop(i)
        worst = max(worst, d)
        misses += d > tol
    return worst, misses


# ---- screenshots --------------------------------------------------------------

def read_png(data):
    """Decode the PNGs vncshot.png writes (8-bit RGB, filter 0). Returns (w, h, rgb)."""
    if not data.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ValueError("not a PNG")
    pos, idat, w, h = 8, b"", None, None
    while pos < len(data):
        n, tag = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if tag == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            if (depth, ctype) != (8, 2):
                raise ValueError("only 8-bit RGB PNGs (as vncshot.py writes them)")
        elif tag == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride = w * 3 + 1
    if any(raw[r * stride] != 0 for r in range(h)):
        raise ValueError("only unfiltered PNG rows (as vncshot.py writes them)")
    return w, h, b"".join(raw[r * stride + 1:(r + 1) * stride] for r in range(h))


def ink_grid(w, h, rgb, cell=CELL):
    """One flag per cell: does any pixel in it differ clearly from the background?
    The top-left cell holds the VNC cursor and is ignored."""
    cols, rows = (w + cell - 1) // cell, (h + cell - 1) // cell
    grid = [[False] * cols for _ in range(rows)]
    for y in range(h):
        row = grid[y // cell]
        base = y * w * 3
        for x in range(0, w, 2):                # every other pixel: strokes are 13 px wide
            i = base + x * 3
            if abs(rgb[i] - BG[0]) + abs(rgb[i + 1] - BG[1]) + abs(rgb[i + 2] - BG[2]) > 60:
                row[x // cell] = True
    grid[0][0] = False
    return grid


def compare_grids(a, b):
    """Cells inked in one grid with no ink within one cell in the other.
    Returns (mismatched cells, inked cells in either, list of (row, col))."""
    rows, cols = len(a), len(a[0])

    def near(g, r, c):
        return any(g[rr][cc] for rr in range(max(0, r - 1), min(rows, r + 2))
                   for cc in range(max(0, c - 1), min(cols, c + 2)))
    bad, inked = [], 0
    for r in range(rows):
        for c in range(cols):
            if a[r][c] or b[r][c]:
                inked += 1
                if (a[r][c] and not near(b, r, c)) or (b[r][c] and not near(a, r, c)):
                    bad.append((r, c))
    return len(bad), inked, bad


def diff_png(w, h, actual, golden, bad, cell=CELL):
    """Actual screen, golden strokes in dim grey under it, mismatched cells framed in red."""
    out = bytearray(actual)
    ink = lambda px, i: abs(px[i] - BG[0]) + abs(px[i + 1] - BG[1]) + abs(px[i + 2] - BG[2]) > 60
    for i in range(0, len(out), 3):
        if not ink(out, i) and ink(golden, i):
            out[i:i + 3] = b"\x60\x60\x60"
    for r, c in bad:
        for y in range(r * cell, min(h, (r + 1) * cell)):
            for x in range(c * cell, min(w, (c + 1) * cell)):
                if y in (r * cell, min(h, (r + 1) * cell) - 1) or x in (c * cell, min(w, (c + 1) * cell) - 1):
                    out[(y * w + x) * 3:(y * w + x) * 3 + 3] = b"\xff\x20\x20"
    return vncshot.png(w, h, bytes(out))


# ---- guests -----------------------------------------------------------------

def free_port(start):
    for port in range(start, start + 200):
        with socket.socket() as s:
            try:
                s.bind(("127.0.0.1", port))
                return port
            except OSError:
                continue
    raise RuntimeError(f"no free port from {start}")


class Guest:
    def __init__(self, name, qmp, ssh_port, vnc_port, proc=None):
        self.name, self.qmp_path, self.ssh_port, self.vnc_port, self.proc = name, qmp, ssh_port, vnc_port, proc
        self.qmp = None
        self.ssh_cmd = ["ssh", "-p", str(ssh_port), "-o", "StrictHostKeyChecking=no",
                        "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
                        "-o", "BatchMode=yes", "-o", "ConnectTimeout=5", "root@localhost"]

    @classmethod
    def boot(cls, image, n, out):
        # ports are picked here and bound by QEMU a moment later: good enough on one machine
        ssh_port = free_port(2232 + 10 * n)
        vnc_port = free_port(5932 + 10 * n)
        qmp = os.path.join(out, f"guest{n}-qmp.sock")
        env = dict(os.environ, TACTILE_QMP=qmp, TACTILE_SSH_PORT=str(ssh_port), TACTILE_VNC_PORT=str(vnc_port),
                   TACTILE_SNAPSHOT="1", TACTILE_MEM=os.environ.get("TACTILE_MEM", "1G"))
        log = open(os.path.join(out, f"guest{n}-serial.log"), "w")
        proc = subprocess.Popen([os.path.join(HERE, "run-qemu.sh"), image], env=env,
                                stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
        return cls(f"guest{n}", qmp, ssh_port, vnc_port, proc)

    def sh(self, cmd, timeout=30, check=True):
        r = subprocess.run(self.ssh_cmd + [GUEST_PATH + cmd], capture_output=True, text=True, timeout=timeout)
        if check and r.returncode != 0:
            raise RuntimeError(f"{self.name}: guest command failed ({r.returncode}): {cmd}\n{r.stderr.strip()}")
        return r.stdout

    def wait_ready(self, timeout=180):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.proc and self.proc.poll() is not None:
                raise RuntimeError(f"{self.name}: QEMU exited ({self.proc.returncode})")
            try:
                if "frames" in self.sh("cat /dev/tactile/stats", timeout=10, check=False):
                    self.qmp = gesture.QMP(self.qmp_path)
                    return
            except subprocess.TimeoutExpired:
                pass
            time.sleep(2)
        raise RuntimeError(f"{self.name}: no driver after {timeout} s")

    def restart_touch(self, options=""):
        """Restart mtouch under tactile-guard, with extra driver options (or the stock config).
        The lab's files live in /dev/shmem (RAM): a driver crash leaves a core dump on the
        guest's small /data, and once that filled up the app's log silently stopped."""
        sed = f"sed 's|options = |options = {options},|' {CONF}" if options else f"cat {CONF}"
        self.sh("slay -f tactile-guard > /dev/null 2>&1; slay -f fingerpaint > /dev/null 2>&1; "
                "slay -f mtouch > /dev/null 2>&1; sleep 1; rm -f /dev/shmem/lab-guard.log; "
                f"{sed} > /dev/shmem/lab-mtouch.conf; "
                "(tactile-guard -d -w /dev/tactile/stats -l /dev/shmem/lab-guard.log -- "
                "mtouch -r -c /dev/shmem/lab-mtouch.conf > /dev/null 2>&1 < /dev/null &); "
                "i=0; while [ ! -e /dev/tactile/stats ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done; "
                "cat /dev/tactile/stats > /dev/null")
        self.sh("rm -f /dev/shmem/lab-fp.log; (fingerpaint -v > /dev/shmem/lab-fp.log 2>&1 < /dev/null &); "
                "i=0; until grep -q '^fingerpaint:' /dev/shmem/lab-fp.log 2>/dev/null || [ $i -ge 50 ]; "
                "do sleep 0.1; i=$((i+1)); done")

    def clear(self):
        """Wipe the app's canvas with its own five-finger gesture, reset the driver's
        counters, and return how many log lines came before the case.

        One app for the whole run, not one per case: on QNX 8.0 a fresh app window
        sometimes stayed off the VNC display behind the previous one's last frame."""
        five = [(0.04 + 0.02 * i, 0.04) for i in range(5)]
        self.qmp.play([[("begin", i, x, y) for i, (x, y) in enumerate(five)],
                       [("end", i, x, y) for i, (x, y) in enumerate(five)]], 0.05)
        time.sleep(0.5)
        return int(self.sh("echo reset > /dev/tactile/stats; wc -l < /dev/shmem/lab-fp.log").split()[0])

    def screen(self, most=6):
        """The guest display as (w, h, rgb), once it has stopped changing. One VNC
        connection stays open: on QNX 8.0 the first update a new connection gets
        can be vncserv's last capture, seconds old."""
        if getattr(self, "vnc", None) is None:
            self.vnc = vncshot.connect("localhost", self.vnc_port, timeout=30)
        s, w, h = self.vnc
        frame, last = bytearray(w * h * 4), None
        for _ in range(most):
            vncshot.request(s, w, h)
            covered = 0
            while covered < w * h:
                covered += vncshot.read_message(s, w, frame)
            if frame == last:
                break
            last = bytes(frame)
        rgb = bytearray(w * h * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = frame[2::4], frame[1::4], frame[0::4]
        return w, h, bytes(rgb)

    def stop(self):
        if getattr(self, "vnc", None):
            self.vnc[0].close()
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(15)
            except subprocess.TimeoutExpired:
                self.proc.kill()


# ---- one case ----------------------------------------------------------------

def run_case(guest, doc, out, update_golden=False):
    name = doc["name"]
    frames, pauses = gesture.from_script(doc, timed=True)
    interval = pauses or doc.get("interval", 0.016)
    want, want_peak = expect(frames)
    t0 = time.monotonic()
    skip = guest.clear()
    w, h, rgb = guest.screen()
    blank = not any(any(row) for row in ink_grid(w, h, rgb))
    sent = guest.qmp.play(frames, interval)
    time.sleep(0.5)                             # let Screen draw the last frames
    app_log = guest.sh(f"tail -n +{skip + 1} /dev/shmem/lab-fp.log")
    app = parse_app_log(app_log)
    stats_text = guest.sh("cat /dev/tactile/stats")
    stats = parse_stats(stats_text)
    w, h, rgb = guest.screen()
    shot = vncshot.png(w, h, rgb)
    with open(os.path.join(out, f"{name}.png"), "wb") as f:
        f.write(shot)
    with open(os.path.join(out, f"{name}.log"), "w") as f:
        f.write(app_log + "\n---- /dev/tactile/stats\n" + stats_text)

    checks = []                                 # (name, ok, detail)
    def check(cname, ok, detail):
        checks.append((cname, bool(ok), detail))

    check("clean", blank, "the canvas was blank before the gesture" if blank else
          "the canvas was not blank before the gesture (the app did not clear)")
    check("frames", stats["frames"] == sent, f"sent {sent}, driver delivered {stats['frames']}")
    check("touches", len(app["touches"]) == len(want) and app["releases"] == len(want),
          f"expected {len(want)} touches and releases, app saw {len(app['touches'])} and {app['releases']}")
    check("fingers", app["peak"] == want_peak, f"expected {want_peak} down at once, app saw {app['peak']}")
    worst, misses = match_positions(want, [(x, y) for _, x, y in app["touches"]], w, h)
    check("positions", misses == 0 and len(app["touches"]) >= len(want),
          f"{misses} of {len(want)} touches more than {POS_TOL} px off; worst {worst:.1f} px")
    golden = os.path.join(GOLDEN, f"{name}.png")
    mismatch = None
    if update_golden:
        os.makedirs(GOLDEN, exist_ok=True)
        with open(golden, "wb") as f:
            f.write(shot)
        check("screen", True, f"golden written: {os.path.relpath(golden, ROOT)}")
    elif not os.path.exists(golden):
        check("screen", False, f"no golden screenshot {os.path.relpath(golden, ROOT)}; run with --update-golden")
    else:
        with open(golden, "rb") as f:
            gw, gh, grgb = read_png(f.read())
        if (gw, gh) != (w, h):
            check("screen", False, f"display is {w}x{h}, golden is {gw}x{gh}")
        else:
            bad, inked, cells = compare_grids(ink_grid(w, h, rgb), ink_grid(gw, gh, grgb))
            mismatch = bad / max(1, inked)
            check("screen", mismatch <= SCREEN_TOL,
                  f"{bad} of {inked} ink cells differ from the golden ({100 * mismatch:.1f}%, limit {100 * SCREEN_TOL:.0f}%)")
            if bad:
                with open(os.path.join(out, f"{name}-diff.png"), "wb") as f:
                    f.write(diff_png(w, h, rgb, grgb, cells))
    if "max_mean_latency_us" in doc:
        budget = doc["max_mean_latency_us"]
        check("latency", stats["mean_us"] is not None and stats["mean_us"] <= budget,
              f"mean {stats['mean_us']} us, budget {budget} us")
    return {"name": name, "guest": guest.name, "seconds": time.monotonic() - t0, "checks": checks,
            "sent": sent, "delivered": stats["frames"], "touches": len(app["touches"]),
            "releases": app["releases"], "want": len(want), "peak": app["peak"], "want_peak": want_peak,
            "worst_px": worst, "mismatch": mismatch, "mean_us": stats["mean_us"],
            "passed": all(ok for _, ok, _ in checks), "description": doc.get("description", "")}


# ---- reports -----------------------------------------------------------------

def junit(results, seconds):
    fails = sum(not r["passed"] for r in results)
    suite = ET.Element("testsuite", name="tactile-lab", tests=str(len(results)), failures=str(fails),
                       errors="0", time=f"{seconds:.1f}")
    for r in results:
        tc = ET.SubElement(suite, "testcase", classname=f"tactile-lab.{r['guest']}", name=r["name"],
                           time=f"{r['seconds']:.1f}")
        bad = [f"{c}: {d}" for c, ok, d in r["checks"] if not ok]
        if bad:
            ET.SubElement(tc, "failure", message=bad[0]).text = "\n".join(bad)
        ET.SubElement(tc, "system-out").text = "\n".join(f"{'ok  ' if ok else 'FAIL'} {c}: {d}"
                                                         for c, ok, d in r["checks"])
    return ET.tostring(ET.ElementTree(suite).getroot(), encoding="unicode")


def markdown(results, seconds, title, notes):
    fails = sum(not r["passed"] for r in results)
    lines = [f"# {title}", "", *notes, "",
             f"**{'PASS' if not fails else 'FAIL'}**: {len(results) - fails} of {len(results)} cases passed "
             f"in {seconds:.0f} s.", "",
             "| Case | Guest | Frames sent / delivered | Touches / releases (expected) | Fingers | "
             "Worst position error | Screen vs golden | Mean latency | Result |",
             "|---|---|---|---|---|---|---|---|---|"]
    for r in results:
        scr = "n/a" if r["mismatch"] is None else f"{100 * r['mismatch']:.1f}% cells differ"
        lines.append(f"| {r['name']} | {r['guest']} | {r['sent']} / {r['delivered']} | "
                     f"{r['touches']} / {r['releases']} ({r['want']}) | {r['peak']} ({r['want_peak']}) | "
                     f"{r['worst_px']:.1f} px | {scr} | {r['mean_us']} µs | "
                     f"{'pass' if r['passed'] else '**FAIL**'} |")
    for r in results:
        bad = [f"- {c}: {d}" for c, ok, d in r["checks"] if not ok]
        if bad:
            lines += ["", f"## {r['name']}: failed", "", *bad]
    return "\n".join(lines) + "\n"


# ---- unit checks ------------------------------------------------------------

def unit():
    frames = gesture.from_script({"frames": [{"0": [0.25, 0.75]}, {"0": [0.3, 0.75], "1": [0.8, 0.2]}, {}]})
    want, peak = expect(frames)
    assert want == [(0.25, 0.75), (0.8, 0.2)] and peak == 2

    log = ("fingerpaint: 1280x768, touch with up to 16 fingers\nevent type 1\n"
           "touch   id 0 at 320,575\nmove    id 0 at 384,575\ntouch   id 1 at 1023,153\n"
           "release id 0 at 384,575\nrelease id 1 at 1023,153\n")
    app = parse_app_log(log)
    assert app == {"touches": [(0, 320, 575), (1, 1023, 153)], "releases": 2, "moves": 1, "peak": 2}
    worst, misses = match_positions(want, [(320, 575), (1023, 153)], 1280, 768)
    assert misses == 0 and worst < 2
    # a mirrored panel (invert_x) puts the first touch at the other side: caught
    worst, misses = match_positions(want, [(1280 - 320, 575), (1280 - 1023, 153)], 1280, 768)
    assert misses == 2 and worst > 400
    assert match_positions(want, [(320, 575)], 1280, 768)[1] == 1                  # one touch lost

    st = parse_stats("device  QEMU\nframes      97\nlatency_us  mean 90.9 max 296.0  (pulse...)\n")
    assert st == {"frames": 97, "mean_us": 90.9}
    assert parse_stats("nothing") == {"frames": None, "mean_us": None}

    # screen: the same stroke matches, a stroke one cell over still matches, a mirrored one does not
    w, h = 64, 48
    def canvas(strokes):
        px = bytearray(bytes(BG) * (w * h))
        for x0, x1, y in strokes:
            for x in range(x0, x1):
                px[(y * w + x) * 3:(y * w + x) * 3 + 3] = b"\xff\x5a\x5f"
        return bytes(px)
    a, b = canvas([(2, 30, 30)]), canvas([(2, 30, 31)])
    near_miss = canvas([(4, 32, 30)])
    mirrored = canvas([(34, 62, 30)])
    g = lambda px: ink_grid(w, h, px)
    assert compare_grids(g(a), g(b))[0] == 0 and compare_grids(g(a), g(near_miss))[0] == 0
    bad, inked, cells = compare_grids(g(a), g(mirrored))
    assert bad > 0 and inked >= bad and all(0 <= r < 3 and 0 <= c < 4 for r, c in cells)
    # PNG round trip through vncshot's encoder, and the diff image decodes too
    assert read_png(vncshot.png(w, h, a)) == (w, h, a)
    dw, dh, drgb = read_png(diff_png(w, h, mirrored, a, cells))
    assert (dw, dh) == (w, h) and drgb[(30 * w + 10) * 3:(30 * w + 10) * 3 + 3] == b"\x60\x60\x60"   # golden shown grey
    try:
        read_png(b"GIF89a")
        raise AssertionError("not a PNG accepted")
    except ValueError:
        pass

    # reports: a failing case shows up as a JUnit failure and in the Markdown
    ok = {"name": "tap", "guest": "guest0", "seconds": 1.0, "checks": [("frames", True, "sent 2")],
          "sent": 2, "delivered": 2, "touches": 1, "releases": 1, "want": 1, "peak": 1, "want_peak": 1,
          "worst_px": 0.5, "mismatch": 0.0, "mean_us": 70.0, "passed": True}
    bad_r = dict(ok, name="pinch", passed=False, checks=[("positions", False, "2 of 2 touches off")])
    root = ET.fromstring(junit([ok, bad_r], 2.0))
    assert root.get("tests") == "2" and root.get("failures") == "1"
    assert root.find("testcase[@name='pinch']/failure").get("message").startswith("positions")
    assert root.find("testcase[@name='tap']/failure") is None
    md = markdown([ok, bad_r], 2.0, "lab", [])
    assert "**FAIL**: 1 of 2" in md and "## pinch: failed" in md

    # the shipped cases are valid scripts with safe names
    cases = os.path.join(ROOT, "tests", "lab", "cases")
    for f in sorted(os.listdir(cases)):
        load_case(os.path.join(cases, f))
    print("tactile_lab.py: unit checks passed")


# ---- main ---------------------------------------------------------------------

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("cases", nargs="*", help="case files (gesture scripts)")
    ap.add_argument("--image", help="boot guests from this image dir (host/make-image.sh output)")
    ap.add_argument("--guests", type=int, default=1, help="with --image: how many guests to boot in parallel")
    ap.add_argument("--attach", action="append", default=[], metavar="QMP,SSHPORT,VNCPORT",
                    help="use a guest that is already running (repeat for several)")
    ap.add_argument("--inject", default="", metavar="OPTS",
                    help="restart the driver with these extra options first, e.g. invert_x=1")
    ap.add_argument("--update-golden", action="store_true", help="write the screenshots as the new goldens")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "lab"), help="report and artifact folder")
    ap.add_argument("--title", default="Tactile touch HMI lab")
    ap.add_argument("--unit", action="store_true", help="run host checks and exit")
    a = ap.parse_args()
    if a.unit:
        unit()
        return 0
    if not a.cases or not (a.image or a.attach):
        ap.error("give case files and --image or --attach")
    cases = [load_case(p) for p in a.cases]
    os.makedirs(a.out, exist_ok=True)

    guests = []
    t0 = time.monotonic()
    try:
        for spec in a.attach:
            qmp, ssh_port, vnc_port = spec.split(",")
            guests.append(Guest(f"guest{len(guests)}", qmp, int(ssh_port), int(vnc_port)))
        if a.image:
            for n in range(a.guests):
                guests.append(Guest.boot(os.path.abspath(a.image), len(guests), a.out))
        for g in guests:
            print(f"{g.name}: waiting for QNX (ssh :{g.ssh_port}, VNC :{g.vnc_port})", flush=True)
        errors = []
        def ready(g):
            try:
                g.wait_ready()
                g.restart_touch(a.inject)
                print(f"{g.name}: QNX up, driver ready{' with ' + a.inject if a.inject else ''}: "
                      f"{g.sh('uname -a').strip()}", flush=True)
            except Exception as e:  # noqa: BLE001 - reported below
                errors.append(e)
        threads = [threading.Thread(target=ready, args=(g,)) for g in guests]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        if errors:
            raise errors[0]
        boot_s = time.monotonic() - t0

        results, lock = [], threading.Lock()
        def worker(g, mine):
            for doc in mine:
                r = run_case(g, doc, a.out, a.update_golden)
                with lock:
                    results.append(r)
                    print(f"{'PASS' if r['passed'] else 'FAIL'} {r['name']:22s} {g.name}  "
                          + "; ".join(f"{c} {'ok' if ok else 'FAIL'}" for c, ok, _ in r["checks"]), flush=True)
        threads = [threading.Thread(target=worker, args=(g, cases[i::len(guests)])) for i, g in enumerate(guests)]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        for g in guests:                        # driver restarts, if any, with their recovery times
            log = g.sh("cat /dev/shmem/lab-guard.log", check=False)
            if log.strip():
                with open(os.path.join(a.out, f"{g.name}-guard.log"), "w") as f:
                    f.write(log)
        if a.attach and a.inject:
            for g in guests[:len(a.attach)]:
                g.restart_touch()               # leave a running guest as it was
    finally:
        for g in guests:
            g.stop()
    order = {d["name"]: i for i, d in enumerate(cases)}
    results.sort(key=lambda r: order[r["name"]])
    seconds = time.monotonic() - t0
    notes = [f"- {len(guests)} QNX 8.0 guest(s) in QEMU, booted and ready in {boot_s:.0f} s",
             f"- driver options injected: `{a.inject}`" if a.inject else "- driver: stock configuration",
             f"- checked {time.strftime('%Y-%m-%d %H:%M UTC', time.gmtime())}; host load average "
             f"{os.getloadavg()[0]:.1f} on {os.cpu_count()} CPUs (latency rises when the host starves the guest)"]
    with open(os.path.join(a.out, "junit.xml"), "w") as f:
        f.write(junit(results, seconds))
    with open(os.path.join(a.out, "report.md"), "w") as f:
        f.write(markdown(results, seconds, a.title, notes))
    fails = sum(not r["passed"] for r in results)
    print(f"tactile-lab: {'PASS' if not fails else 'FAIL'}: {len(results) - fails}/{len(results)} cases; "
          f"report in {os.path.relpath(a.out)}/report.md and junit.xml")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
