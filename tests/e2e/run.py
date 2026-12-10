#!/usr/bin/env python3
"""
End-to-end checks without QNX. Both boot a Linux kernel in QEMU, play
gestures over QMP with host/gesture.py, and compare what the guest reports on
its serial console.

1. virtio-pci: QEMU virtio-multitouch-pci -> Linux's virtio driver -> Tactile's
   parser (src/vinput.c). Proves the parser against QEMU's real event stream.
2. virtio-mmio: QEMU virtio-multitouch-device on the "microvm" machine ->
   Tactile's own transport (src/virtio_mmio.c) and virtqueue (src/virtq.c),
   with no kernel driver. Proves the transport and the queue against QEMU's
   real device (tests/e2e/mmio_init.c).

    python3 tests/e2e/run.py            # uses /boot/vmlinuz-linux and its virtio_input.ko

Needs: qemu-system-x86_64, a static libc, zstd (for .ko.zst modules), cpio.
Exits 0 when every scenario matches, 1 otherwise, 77 when it cannot run here.
"""
import glob
import math
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "host"))
import gesture  # noqa: E402

SKIP = 77
FRAME = re.compile(r"FRAME (\d+) down=(\d+)((?: \d+:-?\d+,-?\d+)*)")


def kernel_and_module():
    """Host kernel image and its virtio_input module path ("" if built in)."""
    candidates = [os.environ.get("TACTILE_KERNEL"), "/boot/vmlinuz-linux",
                  f"/boot/vmlinuz-{os.uname().release}"]
    kernel = next((k for k in candidates if k and os.access(k, os.R_OK)), None)
    if not kernel:
        return None, None
    out = subprocess.run(["file", "-b", kernel], capture_output=True, text=True).stdout
    m = re.search(r"version (\S+)", out)
    ver = m.group(1) if m else os.uname().release
    mods = glob.glob(f"/lib/modules/{ver}/kernel/drivers/virtio/virtio_input.ko*")
    if mods:
        return kernel, mods[0]
    try:
        with open(f"/lib/modules/{ver}/modules.builtin") as f:
            if "virtio_input.ko" in f.read():
                return kernel, ""
    except OSError:
        pass
    return kernel, None


def build_initramfs(work, name, module, sources, flags=()):
    root = os.path.join(work, name)
    for d in ("dev", "proc", "sys"):
        os.makedirs(os.path.join(root, d), exist_ok=True)
    subprocess.run(["cc", "-static", "-O2", "-Wall", "-Wextra", "-Werror", "-std=gnu11", *flags,
                    "-o", os.path.join(root, "init")] + [os.path.join(ROOT, f) for f in sources],
                   check=True)
    ko = os.path.join(root, "virtio_input.ko")
    if not module:
        pass                                # built into the kernel
    elif module.endswith(".zst"):
        subprocess.run(["zstd", "-q", "-d", "-f", module, "-o", ko], check=True)
    elif module.endswith(".xz"):
        subprocess.run(f"xz -dc '{module}' > '{ko}'", shell=True, check=True)
    else:
        shutil.copy(module, ko)
    image = os.path.join(work, name + ".cpio")
    files = subprocess.run(["find", "."], cwd=root, capture_output=True, text=True).stdout
    with open(image, "wb") as f:
        subprocess.run(["cpio", "-o", "-H", "newc", "--quiet"], cwd=root, input=files.encode(),
                       stdout=f, check=True)
    return image


def parse(line):
    m = FRAME.match(line)
    if not m:
        return None
    pts = {}
    for tok in m.group(3).split():
        s, xy = tok.split(":")
        x, y = xy.split(",")
        pts[int(s)] = (int(x), int(y))
    return int(m.group(2)), pts


def dist(pts, a, b):
    (ax, ay), (bx, by) = pts[a], pts[b]
    return math.hypot(ax - bx, ay - by)


def scenarios():
    A = gesture.to_abs
    def tap_ok(fr):
        return fr[0][0] == 1 and fr[0][1][0] == (A(0.5), A(0.5)) and fr[-1][0] == 0
    def swipe_ok(fr):
        return max(d for d, _ in fr) == 3 and fr[-2][1][1][0] == A(0.9) and fr[-1][0] == 0
    def pinch_ok(fr):
        return all(d == 2 for d, _ in fr[:-1]) and dist(fr[0][1], 0, 1) > 2 * dist(fr[-2][1], 0, 1)
    def rotate_ok(fr):
        p0, p1 = fr[0][1], fr[-2][1]
        return abs(dist(p0, 0, 1) - dist(p1, 0, 1)) < 64 and abs(p0[0][1] - p1[0][1]) > 0.9 * gesture.to_abs(0.2)
    def ten_ok(fr):
        return any(d == 10 and len(p) == 10 for d, p in fr) and fr[-1][0] == 0
    def circle_ok(fr):
        return all(d == 1 for d, _ in fr[:-1]) and len({p[0] for _, p in fr[:-1]}) > 40
    return [
        ("tap", gesture.tap(0.5, 0.5), tap_ok),
        ("swipe-3-finger", gesture.swipe(0.1, 0.5, 0.9, 0.5, fingers=3), swipe_ok),
        ("pinch", gesture.pinch(r0=0.3, r1=0.1), pinch_ok),
        ("rotate", gesture.rotate(degrees=90), rotate_ok),
        ("ten-fingers", gesture.fingers(10), ten_ok),
        ("circle", gesture.circle(), circle_ok),
    ]


def run_guest(label, cmd, sock, accel):
    """Boot one guest, play every scenario, return the number of failures."""
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
    lines = queue.Queue()
    threading.Thread(target=lambda: [lines.put(l.strip()) for l in proc.stdout], daemon=True).start()

    def next_line(timeout):
        try:
            return lines.get(timeout=timeout)
        except queue.Empty:
            return None

    failures = 0
    try:
        boot_s = float(os.environ.get("TACTILE_E2E_BOOT_S", "60"))
        deadline = time.monotonic() + boot_s
        console = []
        while True:
            line = next_line(max(0.1, deadline - time.monotonic()))
            if line is None or time.monotonic() > deadline:
                print(f"e2e[{label}]: guest not ready after {boot_s:.0f} s (accel={accel}); last console lines:")
                for l in console[-25:]:
                    print("  |", l)
                return 1
            console.append(line)
            if line.startswith("TACTILE-FAIL"):
                print(f"e2e[{label}]:", line)
                for l in console[-8:-1]:
                    print("  |", l)
                return 1
            if line.startswith("TACTILE-READY"):
                print(f"e2e[{label}]: guest", line[len("TACTILE-READY "):], f"(accel={accel})")
                break
        q = gesture.QMP(sock)
        for name, frames, check in scenarios():
            q.play(frames, interval=0.005)
            got = []
            while len(got) < len(frames):
                line = next_line(5)
                if line is None:
                    break
                f = parse(line)
                if f:
                    got.append(f)
            ok = len(got) == len(frames) and check(got)
            failures += not ok
            print(f"  {'PASS' if ok else 'FAIL'}  {name:15s} sent {len(frames):3d} frames, "
                  f"guest parsed {len(got):3d}, max fingers {max((d for d, _ in got), default=0)}")
        return failures
    finally:
        proc.kill()
        proc.wait()


def main():
    qemu = shutil.which("qemu-system-x86_64")
    kernel, module = kernel_and_module()
    if not (qemu and kernel and module is not None and shutil.which("cpio")):
        print("e2e: skipped (needs qemu-system-x86_64, a Linux kernel and its virtio_input module)")
        return SKIP
    work = tempfile.mkdtemp(prefix="tactile-e2e-")
    accel = "kvm" if os.access("/dev/kvm", os.R_OK | os.W_OK) else "tcg"
    common = [qemu, "-cpu", "max", "-m", "256", "-display", "none", "-kernel", kernel,
              "-append", "console=ttyS0 quiet loglevel=1 rdinit=/init panic=-1",
              "-serial", "stdio", "-no-reboot"]
    try:
        sock = os.path.join(work, "pci.sock")
        image = build_initramfs(work, "pci", module, ["tests/e2e/guest_init.c", "src/vinput.c"])
        failures = run_guest("virtio-pci", common + [
            "-machine", f"q35,accel={accel}", "-initrd", image, "-device", "virtio-multitouch-pci",
            "-qmp", f"unix:{sock},server=on,wait=off"], sock, accel)

        machines = subprocess.run([qemu, "-machine", "help"], capture_output=True, text=True).stdout
        if os.environ.get("TACTILE_E2E_MMIO") == "0" or "microvm" not in machines:
            print("e2e[virtio-mmio]: skipped (this QEMU has no microvm machine)")
        else:
            # acpi=off and auto-kernel-cmdline=off: the kernel never learns the device
            # exists, so Tactile's transport is its only driver. force-legacy=false
            # gives a virtio-mmio version 2 device.
            sock = os.path.join(work, "mmio.sock")
            image = build_initramfs(work, "mmio", "", ["tests/e2e/mmio_init.c", "src/virtio_mmio.c",
                                                       "src/virtq.c", "src/vinput.c"],
                                    ["-I" + os.path.join(ROOT, "tests/qnx-shim")])
            failures += run_guest("virtio-mmio", common + [
                "-machine", f"microvm,accel={accel},acpi=off,auto-kernel-cmdline=off", "-nodefaults",
                "-initrd", image, "-global", "virtio-mmio.force-legacy=false",
                "-device", "virtio-multitouch-device",
                "-qmp", f"unix:{sock},server=on,wait=off"], sock, accel)
        print("e2e:", "all scenarios passed" if not failures else f"{failures} scenario(s) failed")
        return 1 if failures else 0
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
