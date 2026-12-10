#!/usr/bin/env python3
"""
vncshot.py: save one frame of a VNC server as a PNG. Python standard library only.

QNX 8.0 has no VirtIO display driver under the free licence, so the QNX guest
runs Screen on a virtual display and QNX's own VNC server (vncserv) shows it.
This grabs a picture of that display from the host:

    host/vncshot.py localhost:5900 screen.png

It speaks just enough of the RFB protocol (RFC 6143): version 3.8, no
authentication, one full raw-encoded framebuffer update.
"""
import socket
import struct
import sys
import zlib


def recv_exact(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("VNC server closed the connection")
        buf += chunk
    return bytes(buf)


def connect(host, port, timeout=10.0):
    """Handshake with the server. Returns (socket, width, height); pixels will
    arrive raw, 4 bytes each: blue, green, red, unused."""
    s = socket.create_connection((host, port), timeout=timeout)
    try:
        s.settimeout(timeout)
        version = recv_exact(s, 12)
        if not version.startswith(b"RFB "):
            raise ConnectionError(f"not a VNC server: {version!r}")
        minor = int(version[8:11])
        s.sendall(b"RFB 003.008\n" if minor >= 8 else b"RFB 003.003\n")
        if minor >= 7:
            types = recv_exact(s, recv_exact(s, 1)[0])
            if not types:                           # zero types: a reason string follows
                reason = recv_exact(s, struct.unpack(">I", recv_exact(s, 4))[0])
                raise ConnectionError(f"VNC server refused: {reason.decode(errors='replace')}")
            if 1 not in types:
                raise ConnectionError("VNC server wants a password; start vncserv without -auth")
            s.sendall(b"\x01")                      # security type None
            if minor >= 8 and struct.unpack(">I", recv_exact(s, 4))[0] != 0:
                raise ConnectionError("VNC security handshake failed")
        elif struct.unpack(">I", recv_exact(s, 4))[0] != 1:
            raise ConnectionError("VNC server wants a password; start vncserv without -auth")
        s.sendall(b"\x01")                          # ClientInit: shared
        width, height = struct.unpack(">HH", recv_exact(s, 4))
        recv_exact(s, 16)                           # the server's pixel format; we set our own
        recv_exact(s, struct.unpack(">I", recv_exact(s, 4))[0])     # desktop name

        # SetPixelFormat: 32 bits, little endian, red at bit 16 (bytes on the wire: B G R x)
        s.sendall(struct.pack(">BxxxBBBBHHHBBBxxx", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0))
        s.sendall(struct.pack(">BxHi", 2, 1, 0))    # SetEncodings: raw only
        return s, width, height
    except BaseException:
        s.close()
        raise


def request(s, width, height, incremental=False):
    """Ask for a framebuffer update (the whole display, or only what changed)."""
    s.sendall(struct.pack(">BBHHHH", 3, int(incremental), 0, 0, width, height))


def read_message(s, width, frame, bpp=4):
    """Read one server message; rectangles are written into frame (width pixels
    per row, bpp bytes per pixel: BGRX unless the caller set another format).
    Returns the number of pixels updated (0 for other messages)."""
    kind = recv_exact(s, 1)[0]
    done = 0
    if kind == 0:                                   # FramebufferUpdate
        for _ in range(struct.unpack(">xH", recv_exact(s, 3))[0]):
            x, y, w, h, enc = struct.unpack(">HHHHi", recv_exact(s, 12))
            if enc != 0:
                raise ConnectionError(f"unexpected VNC encoding {enc}")
            data = recv_exact(s, w * h * bpp)
            if x == 0 and w == width:               # full-width rectangle: one copy
                frame[y * width * bpp:(y + h) * width * bpp] = data
            else:
                for row in range(h):
                    dst = ((y + row) * width + x) * bpp
                    frame[dst:dst + w * bpp] = data[row * w * bpp:(row + 1) * w * bpp]
            done += w * h
    elif kind == 1:                                 # SetColourMapEntries
        recv_exact(s, 6 * struct.unpack(">xHH", recv_exact(s, 5))[1])
    elif kind == 2:                                 # Bell
        pass
    elif kind == 3:                                 # ServerCutText
        recv_exact(s, struct.unpack(">xxxI", recv_exact(s, 7))[0])
    else:
        raise ConnectionError(f"unexpected VNC message {kind}")
    return done


def grab(host, port, timeout=10.0):
    """Returns (width, height, rgb bytes) of the server's framebuffer."""
    s, width, height = connect(host, port, timeout)
    with s:
        frame = bytearray(width * height * 4)
        request(s, width, height)
        covered = 0
        while covered < width * height:
            covered += read_message(s, width, frame)
    rgb = bytearray(width * height * 3)
    rgb[0::3], rgb[1::3], rgb[2::3] = frame[2::4], frame[1::4], frame[0::4]
    return width, height, bytes(rgb)


def png(width, height, rgb):
    """Encode 8-bit RGB as a PNG file."""
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    rows = b"".join(b"\x00" + rgb[y * width * 3:(y + 1) * width * 3] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def parse_address(text):
    host, _, port = text.rpartition(":")
    return host or "localhost", int(port)


def main():
    if len(sys.argv) != 3:
        print(__doc__.strip().split("\n\n")[0] + "\n\nusage: vncshot.py HOST:PORT out.png", file=sys.stderr)
        return 2
    width, height, rgb = grab(*parse_address(sys.argv[1]))
    with open(sys.argv[2], "wb") as f:
        f.write(png(width, height, rgb))
    colours = len({rgb[i:i + 3] for i in range(0, len(rgb), 3 * 97)})
    print(f"{sys.argv[2]}: {width}x{height}, {colours} colours sampled")
    return 0


if __name__ == "__main__":
    sys.exit(main())
