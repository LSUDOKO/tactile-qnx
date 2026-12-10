#!/usr/bin/env python3
"""
vncrec.py: record a VNC server's display to an mp4. Python standard library
plus ffmpeg.

Records the QNX guest's Screen display through QNX's VNC server (see
host/run-qemu.sh), for demo footage:

    host/vncrec.py localhost:5900 out.mp4 --seconds 10

One RFB connection stays open. The display is asked for as fast as the server
answers and every answer updates a frame buffer; the buffer is written to
ffmpeg once per 1/30 s of wall-clock time, so the clip plays at real speed
even when the server is slower than that.

Pixels travel as 16-bit RGB565 by default: QNX's vncserv sends the whole
display every time, and through QEMU's user-mode network that gave about 18
updates a second at 16 bits against 12 at 32 bits (measured). Use --depth 32
for exact colours.
"""
import argparse
import struct
import subprocess
import sys
import threading
import time

import vncshot


def record(host, port, out, seconds, fps=30, crf=18, depth=16):
    s, width, height = vncshot.connect(host, port)
    bpp, pix_fmt = 4, "bgr0"
    if depth == 16:                                 # SetPixelFormat: RGB565, little endian
        s.sendall(struct.pack(">BxxxBBBBHHHBBBxxx", 0, 16, 16, 0, 1, 31, 63, 31, 11, 5, 0))
        bpp, pix_fmt = 2, "rgb565le"
    frame = bytearray(width * height * bpp)
    vncshot.request(s, width, height)
    covered = 0
    while covered < width * height:                 # first full frame before the clock starts
        covered += vncshot.read_message(s, width, frame, bpp)
    enc = subprocess.Popen(
        ["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", pix_fmt, "-s", f"{width}x{height}",
         "-r", str(fps), "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", str(crf),
         "-pix_fmt", "yuv420p", "-movflags", "+faststart", out], stdin=subprocess.PIPE)
    updates = [0]
    stop = threading.Event()

    def pump():                                     # network side: keep the buffer fresh
        try:
            while not stop.is_set():
                vncshot.request(s, width, height)
                while not vncshot.read_message(s, width, frame, bpp):
                    pass
                updates[0] += 1
        except (OSError, ConnectionError):
            pass                                    # socket closed at the end of the recording

    threading.Thread(target=pump, daemon=True).start()
    start = time.monotonic()
    written = 0
    total = int(seconds * fps)
    try:
        while written < total:                      # encoder side: one frame per 1/fps of real time
            delay = start + (written + 1) / fps - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            enc.stdin.write(bytes(frame))           # a copy, so an update cannot tear it mid-write
            written += 1
    finally:
        stop.set()
        enc.stdin.close()
        enc.wait()
        s.close()
    updates = updates[0]
    return width, height, written, updates


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("server", help="HOST:PORT of the VNC server")
    ap.add_argument("out", help="output .mp4")
    ap.add_argument("--seconds", type=float, default=10)
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--depth", type=int, choices=(16, 32), default=16, help="bits per pixel on the wire")
    a = ap.parse_args()
    w, h, frames, updates = record(*vncshot.parse_address(a.server), a.out, a.seconds, a.fps, depth=a.depth)
    print(f"{a.out}: {w}x{h}, {frames} frames at {a.fps} fps, "
          f"{updates} display updates received ({updates / a.seconds:.1f} per second)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
