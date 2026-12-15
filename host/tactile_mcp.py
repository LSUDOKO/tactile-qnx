#!/usr/bin/env python3
"""
tactile_mcp.py: a Model Context Protocol server that lets an AI agent see and
touch a QNX guest. The agent takes a screenshot of the guest display, decides
what to do, and taps, swipes or pinches; the touches reach QNX through the
virtio multitouch device and the Tactile driver, like a real finger.

It talks to QEMU's QMP socket (the one host/run-qemu.sh opens) and speaks MCP
over stdio. Python standard library only.

    host/tactile_mcp.py --qmp /tmp/tactile-qmp.sock --vnc localhost:5900    # run as an MCP server
    host/tactile_mcp.py --unit                          # protocol checks, no QEMU
    host/tactile_mcp.py --self-test                     # start QEMU, drive every tool

Register it with an MCP client, for example in .mcp.json:

    {"mcpServers": {"tactile": {"command": "python3",
        "args": ["host/tactile_mcp.py", "--qmp", "/tmp/tactile-qmp.sock", "--vnc", "localhost:5900"]}}}

--vnc is where screenshots come from: the VNC server of the QNX guest
(vncserv, forwarded to the host by host/run-qemu.sh). A QNX 8.0 guest draws
on Screen's virtual display, which QEMU's own display does not show. Without
--vnc the screenshot is QEMU's display (QMP screendump).

Set TACTILE_SSH (for example "ssh -p 2222 root@localhost") to also offer the
driver_stats tool, which reads /dev/tactile/stats in the guest.
"""
import argparse
import base64
import json
import os
import re
import shlex
import shutil
import socket
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gesture  # noqa: E402
import vncshot  # noqa: E402

PROTOCOLS = ("2025-06-18", "2025-03-26", "2024-11-05")
MAX_FRAMES = 2000       # about 30 s of touch at 60 frames a second
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CASES = os.path.join(REPO, "tests", "lab", "cases")

XY = {"type": "number", "minimum": 0, "maximum": 1}


def tool(name, description, props, required=()):
    return {"name": name, "description": description,
            "inputSchema": {"type": "object", "properties": props, "required": list(required)}}


TOOLS = [
    tool("screenshot",
         "Capture the guest display as a PNG image. Look at it before and after touching, "
         "to find targets and to check what the touch did.", {}),
    tool("tap", "Tap once with one finger. x and y are fractions of the screen: "
         "0,0 is the top left corner and 1,1 the bottom right.",
         {"x": XY, "y": XY}, ("x", "y")),
    tool("long_press", "Press and hold one finger at a point.",
         {"x": XY, "y": XY,
          "ms": {"type": "integer", "minimum": 100, "maximum": 5000, "default": 800}},
         ("x", "y")),
    tool("swipe", "Drag from (x1, y1) to (x2, y2) with one to ten fingers side by side.",
         {"x1": XY, "y1": XY, "x2": XY, "y2": XY,
          "fingers": {"type": "integer", "minimum": 1, "maximum": 10, "default": 1},
          "ms": {"type": "integer", "minimum": 50, "maximum": 5000, "default": 320}},
         ("x1", "y1", "x2", "y2")),
    tool("pinch", "Two fingers centred on (x, y) move from from_radius to to_radius apart. "
         "A smaller to_radius pinches in (zoom out); a larger one spreads (zoom in).",
         {"x": XY, "y": XY, "from_radius": XY, "to_radius": XY}, ("x", "y", "from_radius", "to_radius")),
    tool("rotate", "Two fingers turn around (x, y) by a number of degrees.",
         {"x": XY, "y": XY, "radius": XY,
          "degrees": {"type": "number", "minimum": -360, "maximum": 360}},
         ("x", "y", "degrees")),
    tool("play_script", "Play any multi-finger gesture. frames is a list; each frame maps a slot "
         "number (\"0\" to \"9\") to [x, y] for every finger that is down in that frame. A finger "
         "that appears is put down, one that stays is moved, one that is missing is lifted.",
         {"frames": {"type": "array", "items": {"type": "object"}, "maxItems": MAX_FRAMES},
          "interval_ms": {"type": "integer", "minimum": 1, "maximum": 1000, "default": 16}},
         ("frames",)),
    tool("save_test", "Save every touch sent since the last save (or since the server started) as a "
         "regression case for host/tactile_lab.py: a gesture script in tests/lab/cases/<name>.json "
         "that replays the same touches into any QNX guest. Use it when a touch sequence shows a bug, "
         "so the finding becomes a reproducible test.",
         {"name": {"type": "string", "pattern": "^[a-z0-9][a-z0-9-]{0,47}$"},
          "description": {"type": "string", "maxLength": 500},
          "overwrite": {"type": "boolean", "default": False}},
         ("name",)),
    tool("driver_stats", "Read the Tactile driver's counters and latency histogram from the guest "
         "(/dev/tactile/stats). Needs TACTILE_SSH to be set where the server runs.", {}),
]


class ToolError(Exception):
    """A problem the agent can fix or should know about; returned with isError."""


def num(args, key, lo, hi, default=None):
    v = args.get(key, default)
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        raise ToolError(f"{key} must be a number from {lo} to {hi}")
    if not lo <= v <= hi:
        raise ToolError(f"{key} must be from {lo} to {hi}, got {v}")
    return v


def frames_for(name, a):
    """Turn a touch tool call into (frames, seconds between frames)."""
    step = 0.016
    if name == "tap":
        return gesture.tap(num(a, "x", 0, 1), num(a, "y", 0, 1)), step
    if name == "long_press":
        x, y = num(a, "x", 0, 1), num(a, "y", 0, 1)
        holds = int(num(a, "ms", 100, 5000, 800) / 16)
        return [[("begin", 0, x, y)]] + [[("move", 0, x, y)]] * holds + [[("end", 0, x, y)]], step
    if name == "swipe":
        steps = max(2, int(num(a, "ms", 50, 5000, 320) / 16))
        return gesture.swipe(num(a, "x1", 0, 1), num(a, "y1", 0, 1), num(a, "x2", 0, 1),
                             num(a, "y2", 0, 1), int(num(a, "fingers", 1, 10, 1)), steps), step
    if name == "pinch":
        return gesture.pinch(num(a, "x", 0, 1), num(a, "y", 0, 1), num(a, "from_radius", 0, 1),
                             num(a, "to_radius", 0, 1)), step
    if name == "rotate":
        return gesture.rotate(num(a, "x", 0, 1), num(a, "y", 0, 1), num(a, "radius", 0, 1, 0.2),
                              num(a, "degrees", -360, 360)), step
    if name == "play_script":
        frames = a.get("frames")
        if not isinstance(frames, list) or not 1 <= len(frames) <= MAX_FRAMES:
            raise ToolError(f"frames must be a list of 1 to {MAX_FRAMES} frames")
        try:
            out = gesture.from_script({"frames": frames})
        except (ValueError, TypeError, AttributeError) as e:
            raise ToolError(f"bad script: {e}")
        for frame in out:
            for _, _, x, y in frame:
                if not (0 <= x <= 1 and 0 <= y <= 1):
                    raise ToolError("positions must be fractions from 0 to 1")
        return out, num(a, "interval_ms", 1, 1000, 16) / 1000
    raise KeyError(name)


class Server:
    def __init__(self, qmp_path, device=None, ssh=None, vnc=None, cases=CASES):
        self.qmp_path, self.device, self.ssh, self.vnc, self.cases = qmp_path, device, ssh, vnc, cases
        self.qmp = None
        self.session = []           # every frame played since the last save_test

    def _qmp(self):
        if self.qmp is None:
            try:
                self.qmp = gesture.QMP(self.qmp_path, timeout=5)
            except OSError as e:
                raise ToolError(f"cannot reach QEMU at {self.qmp_path}: {e}. Is the guest running?")
        return self.qmp

    def _retry(self, fn):
        """QEMU may have been restarted since the last call: reconnect once."""
        try:
            return fn(self._qmp())
        except (OSError, ConnectionError):
            self.qmp = None
            return fn(self._qmp())

    def call(self, name, args):
        if name == "screenshot":
            return self.screenshot()
        if name == "driver_stats":
            return self.stats()
        if name == "save_test":
            return self.save_test(args)
        frames, step = frames_for(name, args)
        try:
            n = self._retry(lambda q: q.play(frames, step, self.device))
        except RuntimeError as e:
            raise ToolError(f"QEMU refused the touch: {e}")
        self.session += frames
        fingers = max(len(f) for f in frames)
        return [{"type": "text", "text": f"{name}: sent {n} frames, up to {fingers} finger(s)"}]

    def screenshot(self):
        if self.vnc:
            try:
                data = vncshot.png(*vncshot.grab(*vncshot.parse_address(self.vnc), timeout=10))
            except (OSError, ConnectionError, ValueError) as e:
                raise ToolError(f"cannot read the guest display over VNC at {self.vnc}: {e}")
            return [{"type": "image", "data": base64.b64encode(data).decode(), "mimeType": "image/png"}]
        fd, path = tempfile.mkstemp(prefix="tactile-shot-", suffix=".png")
        os.close(fd)
        try:
            self._retry(lambda q: q.cmd("screendump", filename=path, format="png"))
            with open(path, "rb") as f:
                data = f.read()
        except RuntimeError as e:
            raise ToolError(f"QEMU could not capture the display: {e}")
        finally:
            os.unlink(path)
        if not data.startswith(b"\x89PNG"):
            raise ToolError("QEMU did not write a PNG (does the guest have a display device?)")
        return [{"type": "image", "data": base64.b64encode(data).decode(), "mimeType": "image/png"}]

    def save_test(self, a):
        name = a.get("name")
        if not isinstance(name, str) or not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,47}", name):
            raise ToolError("name must be 1 to 48 lower-case letters, digits or dashes, starting with a letter or digit")
        desc = a.get("description", "")
        if not isinstance(desc, str) or len(desc) > 500:
            raise ToolError("description must be a string of at most 500 characters")
        if not self.session:
            raise ToolError("nothing to save: no touch has been sent since the last save")
        path = os.path.join(self.cases, name + ".json")
        if os.path.exists(path) and a.get("overwrite") is not True:
            raise ToolError(f"{name}.json exists; pass overwrite: true to replace it")
        doc = {"name": name, "description": desc or "Recorded from an MCP agent session."}
        doc.update(gesture.to_script(self.session))
        os.makedirs(self.cases, exist_ok=True)
        with open(path, "w") as f:
            json.dump(doc, f)
            f.write("\n")
        n, self.session = len(self.session), []
        if path.startswith(REPO + os.sep):
            path = os.path.relpath(path, REPO)          # the repo's own cases dir: say it short
        return [{"type": "text", "text": f"saved {n} frames as {path}. Replay and check it with: "
                 f"host/tactile_lab.py {path} --attach QMP,SSHPORT,VNCPORT (add --update-golden once "
                 f"to record its reference screenshot)"}]

    def stats(self):
        if not self.ssh:
            raise ToolError("driver_stats needs TACTILE_SSH, for example 'ssh -p 2222 root@localhost'")
        cmd = shlex.split(self.ssh) + ["-o", "BatchMode=yes", "-o", "ConnectTimeout=5",
                                       "cat", "/dev/tactile/stats"]
        try:
            r = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
        except (OSError, subprocess.TimeoutExpired) as e:
            raise ToolError(f"could not run ssh: {e}")
        if r.returncode != 0:
            raise ToolError(f"reading the stats failed: {r.stderr.strip() or r.returncode}")
        return [{"type": "text", "text": r.stdout}]

    # ---- MCP over JSON-RPC --------------------------------------------------

    def handle(self, msg):
        """One JSON-RPC message in; the reply dict, or None for a notification."""
        mid, method, params = msg.get("id"), msg.get("method"), msg.get("params") or {}
        if mid is None:
            return None                         # notifications need no answer
        def ok(result):
            return {"jsonrpc": "2.0", "id": mid, "result": result}
        def err(code, text):
            return {"jsonrpc": "2.0", "id": mid, "error": {"code": code, "message": text}}
        if method == "initialize":
            want = params.get("protocolVersion")
            return ok({"protocolVersion": want if want in PROTOCOLS else PROTOCOLS[0],
                       "capabilities": {"tools": {}},
                       "serverInfo": {"name": "tactile", "version": "0.7.0"},
                       "instructions": "Take a screenshot first. Coordinates are fractions of the "
                                       "screen, 0,0 top left. Take another screenshot after a touch "
                                       "to see its effect."})
        if method == "ping":
            return ok({})
        if method == "tools/list":
            return ok({"tools": TOOLS})
        if method == "tools/call":
            name, args = params.get("name"), params.get("arguments") or {}
            if name not in {t["name"] for t in TOOLS}:
                return err(-32602, f"unknown tool: {name}")
            if not isinstance(args, dict):
                return err(-32602, "arguments must be an object")
            try:
                return ok({"content": self.call(name, args)})
            except ToolError as e:              # the agent reads this and can correct itself
                return ok({"content": [{"type": "text", "text": str(e)}], "isError": True})
        return err(-32601, f"method not found: {method}")

    def serve(self, stdin, stdout):
        for line in stdin:
            line = line.strip()
            if not line:
                continue
            try:
                msg = json.loads(line)
            except ValueError:
                reply = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "parse error"}}
            else:
                reply = self.handle(msg) if isinstance(msg, dict) else None
            if reply is not None:
                stdout.write(json.dumps(reply) + "\n")      # one message per line, no newlines inside
                stdout.flush()


# ---- checks -----------------------------------------------------------------

class FakeQMP:
    """Records what would be sent to QEMU."""
    def __init__(self):
        self.played = []

    def play(self, frames, interval, device=None):
        self.played.append((frames, interval))
        return len(frames)

    def cmd(self, name, **args):
        with open(args["filename"], "wb") as f:
            f.write(b"\x89PNG\r\n\x1a\nfake")
        return {}


def unit():
    s = Server("/nonexistent")
    s.qmp = fake = FakeQMP()
    call = lambda name, **a: s.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                       "params": {"name": name, "arguments": a}})

    r = s.handle({"jsonrpc": "2.0", "id": 0, "method": "initialize",
                  "params": {"protocolVersion": "2024-11-05"}})["result"]
    assert r["protocolVersion"] == "2024-11-05" and "tools" in r["capabilities"]
    r = s.handle({"jsonrpc": "2.0", "id": 0, "method": "initialize", "params": {"protocolVersion": "1999"}})
    assert r["result"]["protocolVersion"] == PROTOCOLS[0]
    assert s.handle({"jsonrpc": "2.0", "method": "notifications/initialized"}) is None
    assert s.handle({"jsonrpc": "2.0", "id": 2, "method": "ping"})["result"] == {}
    listed = s.handle({"jsonrpc": "2.0", "id": 3, "method": "tools/list"})["result"]["tools"]
    assert {t["name"] for t in listed} >= {"screenshot", "tap", "swipe", "pinch", "play_script"}
    assert all(t["inputSchema"]["type"] == "object" and t["description"] for t in listed)
    assert s.handle({"jsonrpc": "2.0", "id": 4, "method": "nope"})["error"]["code"] == -32601
    assert call("fly")["error"]["code"] == -32602

    assert "sent 2 frames" in call("tap", x=0.5, y=0.25)["result"]["content"][0]["text"]
    assert fake.played[-1][0][0] == [("begin", 0, 0.5, 0.25)]
    call("swipe", x1=0.1, y1=0.5, x2=0.9, y2=0.5, fingers=3, ms=160)
    assert len(fake.played[-1][0]) == 12 and len(fake.played[-1][0][0]) == 3    # 10 steps + down + up
    call("long_press", x=0.2, y=0.2, ms=320)
    assert len(fake.played[-1][0]) == 22
    call("pinch", x=0.5, y=0.5, from_radius=0.1, to_radius=0.3)
    first, last = fake.played[-1][0][0], fake.played[-1][0][-2]
    assert abs(last[1][2] - last[0][2]) > abs(first[1][2] - first[0][2])        # fingers spread
    r = call("play_script", frames=[{"0": [0.1, 0.1]}, {"0": [0.2, 0.2], "1": [0.8, 0.8]}], interval_ms=5)
    assert "up to 2 finger" in r["result"]["content"][0]["text"] and fake.played[-1][1] == 0.005

    # bad input comes back as a tool error the agent can read, and nothing is sent
    sent = len(fake.played)
    for bad in (dict(name="tap", x=1.5, y=0.5), dict(name="tap", x="left", y=0.5), dict(name="tap", x=0.5),
                dict(name="swipe", x1=0, y1=0, x2=1, y2=1, fingers=11),
                dict(name="play_script", frames=[]), dict(name="play_script", frames=[{"12": [0, 0]}]),
                dict(name="play_script", frames=[{"0": [2, 0]}]), dict(name="play_script", frames="x"),
                dict(name="driver_stats")):
        res = call(**bad)["result"]
        assert res.get("isError") is True and res["content"][0]["text"], bad
    assert len(fake.played) == sent

    # save_test: the touches so far become a lab case that replays the same frames
    tmp = tempfile.mkdtemp(prefix="tactile-mcp-cases-")
    s.cases, s.session = tmp, []
    save = lambda **a: s.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                 "params": {"name": "save_test", "arguments": a}})
    assert save(name="empty")["result"]["isError"]                 # nothing sent yet
    call("tap", x=0.25, y=0.75)
    call("swipe", x1=0.1, y1=0.2, x2=0.6, y2=0.2, fingers=2, ms=160)
    sent = fake.played[-2][0] + fake.played[-1][0]
    for bad in ("../escape", "Upper", "", "a" * 49, 7):
        assert save(name=bad)["result"]["isError"], bad
    r = save(name="agent-found-1", description="two-finger swipe after a tap")["result"]
    assert not r.get("isError") and "agent-found-1.json" in r["content"][0]["text"]
    with open(os.path.join(tmp, "agent-found-1.json")) as f:
        doc = json.load(f)
    assert doc["name"] == "agent-found-1" and len(doc["frames"]) == len(sent)
    replay = gesture.from_script(doc)
    assert [[e[:2] for e in fr] for fr in replay] == [[e[:2] for e in fr] for fr in sent]
    assert save(name="agent-found-2")["result"]["isError"]         # session was emptied
    call("tap", x=0.5, y=0.5)
    assert save(name="agent-found-1")["result"]["isError"]         # no silent overwrite
    assert not save(name="agent-found-1", overwrite=True)["result"].get("isError")
    shutil.rmtree(tmp)

    img = call("screenshot")["result"]["content"][0]
    assert img["type"] == "image" and img["mimeType"] == "image/png"
    assert base64.b64decode(img["data"]).startswith(b"\x89PNG")

    # no VNC server there: a clear tool error too
    res = Server("/nonexistent", vnc="127.0.0.1:1").handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                                           "params": {"name": "screenshot", "arguments": {}}})
    assert res["result"]["isError"] and "over VNC" in res["result"]["content"][0]["text"]
    # PNG encoding of a VNC frame: a 2x1 image, red then blue
    data = vncshot.png(2, 1, bytes([255, 0, 0, 0, 0, 255]))
    assert data.startswith(b"\x89PNG") and b"IHDR" in data and b"IEND" in data

    # QEMU not running: a clear tool error, not a crash
    res = Server("/nonexistent/qmp.sock").handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                                 "params": {"name": "tap", "arguments": {"x": 0, "y": 0}}})
    assert res["result"]["isError"] and "cannot reach QEMU" in res["result"]["content"][0]["text"]
    print("tactile_mcp.py: unit checks passed")


def self_test(qemu):
    """Start QEMU and this server as real processes and speak MCP to it over pipes."""
    if not shutil.which(qemu):
        print(f"self-test: {qemu} not found", file=sys.stderr)
        return 1
    tmp = tempfile.mkdtemp(prefix="tactile-mcp-")
    sock = os.path.join(tmp, "qmp.sock")
    with socket.socket() as probe:              # a free TCP port for QEMU's VNC server
        probe.bind(("127.0.0.1", 0))
        vnc_port = probe.getsockname()[1]
    vm = subprocess.Popen([qemu, "-machine", "q35", "-display", "none", "-nodefaults",
                           "-device", "VGA", "-device", "virtio-multitouch-pci",
                           "-vnc", f"127.0.0.1:{vnc_port - 5900}" if vnc_port >= 5900 else "none",
                           "-qmp", f"unix:{sock},server=on,wait=off"],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    srv = subprocess.Popen([sys.executable, os.path.abspath(__file__), "--qmp", sock],
                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    ids = iter(range(1, 1000))

    def rpc(method, **params):
        srv.stdin.write(json.dumps({"jsonrpc": "2.0", "id": next(ids), "method": method,
                                    "params": params}) + "\n")
        srv.stdin.flush()
        return json.loads(srv.stdout.readline())

    def call(name, **args):
        return rpc("tools/call", name=name, arguments=args)["result"]

    try:
        gesture.QMP(sock).sock.close()          # wait until QEMU listens
        assert rpc("initialize", protocolVersion=PROTOCOLS[0], capabilities={},
                   clientInfo={"name": "self-test", "version": "0"})["result"]["serverInfo"]["name"] == "tactile"
        names = [t["name"] for t in rpc("tools/list")["result"]["tools"]]
        for name, args in [("tap", dict(x=0.5, y=0.5)),
                           ("long_press", dict(x=0.3, y=0.3, ms=160)),
                           ("swipe", dict(x1=0.1, y1=0.5, x2=0.9, y2=0.5, fingers=2, ms=160)),
                           ("pinch", dict(x=0.5, y=0.5, from_radius=0.3, to_radius=0.1)),
                           ("rotate", dict(x=0.5, y=0.5, degrees=90)),
                           ("play_script", dict(frames=[{"0": [0.2, 0.2]}, {"0": [0.3, 0.3], "1": [0.7, 0.7]}],
                                                interval_ms=1))]:
            res = call(name, **args)
            assert not res.get("isError"), res
            print(f"  {name:12s} {res['content'][0]['text']}")
        img = call("screenshot")
        assert not img.get("isError"), img
        png = base64.b64decode(img["content"][0]["data"])
        assert png.startswith(b"\x89PNG")
        print(f"  screenshot   PNG, {len(png)} bytes")
        if vnc_port >= 5900:                    # the same tool through a VNC server
            vsrv = Server(sock, vnc=f"127.0.0.1:{vnc_port}")
            vpng = base64.b64decode(vsrv.screenshot()[0]["data"])
            assert vpng.startswith(b"\x89PNG") and len(vpng) > 100
            print(f"  screenshot   over VNC: PNG, {len(vpng)} bytes")
        assert call("tap", x=7, y=0)["isError"]
        print(f"self-test: MCP server drove QEMU with {len(names)} tools listed")
        return 0
    finally:
        srv.stdin.close()
        srv.wait(5)
        vm.terminate()
        vm.wait(5)
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--qmp", default="/tmp/tactile-qmp.sock", help="QMP unix socket of the guest")
    ap.add_argument("--device", help="QOM id of the multitouch device, if several")
    ap.add_argument("--vnc", metavar="HOST:PORT", help="take screenshots from this VNC server (the QNX guest's vncserv)")
    ap.add_argument("--unit", action="store_true", help="run protocol checks and exit")
    ap.add_argument("--self-test", action="store_true", help="drive every tool against a real QEMU")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    a = ap.parse_args()
    if a.unit:
        unit()
        return 0
    if a.self_test:
        return self_test(a.qemu)
    Server(a.qmp, a.device, os.environ.get("TACTILE_SSH"), a.vnc).serve(sys.stdin, sys.stdout)
    return 0


if __name__ == "__main__":
    sys.exit(main())
