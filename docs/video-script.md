# Demo film: shot list (1:35)

The submission video is a 95-second film with no narration: on-screen lines,
music and placed sounds. The Devpost rules ask for a public video under
3 minutes with no copyrighted music; the soundtrack is synthesised by
[`docs/film/make_audio.py`](film/make_audio.py) from nothing but sine waves and noise.

Everything that looks like a product in the film is a recording of the real
thing: the QNX display captured over VNC with `host/vncrec.py`, and host
terminal sessions recorded with `vhs`. The only drawn elements are the lines
of type, the logo, the coloured finger dots and the architecture diagram.

The idea: the film is edited by fingers. A tap cuts, a pinch dives into the
next shot, a swipe carries the frame away, ten fingers gather into the logo.

| Time | Shot | Real footage | Line on screen |
|---|---|---|---|
| 0:00 | A mouse pointer alone on a dark ground; one finger taps | none | "QNX 8.0 in a virtual machine has no touchscreen driver." |
| 0:04 | Ten fingers land and draw on the QNX display | `fingerpaint` on QNX 8.0, `gesture.py fingers --count 10` | "Now it has ten fingers." |
| 0:10 | The logo draws itself from two finger trails | none | "a virtio multitouch driver for QNX 8.0" |
| 0:13 | Pinch, rotation, then the whole drawing built gesture by gesture | `gesture.py pinch`, `rotate`, then a circle, a three-finger swipe, a pinch, a rotation and a four-finger swipe | none |
| 0:27 | The camera follows one touch through the architecture | the Excalidraw diagram | none |
| 0:38 | What else it does | none | "It measures its own latency. It repairs itself after a device reset. It records a session and replays it. It speaks virtio-pci and virtio-mmio." |
| 0:44 | The gesture check passes | `tests/qnx/verify-gestures.sh` | "Every finger arrives. Every finger lifts." |
| 0:49 | Latency idle, then with both CPUs busy | `tests/qnx/latency-report.sh` | "The driver times itself." "Now both CPUs are 98% busy." |
| 0:57 | The driver is made to crash every 300 frames while the app keeps drawing | `start-tactile.sh fault`, `fingerpaint`, `/tmp/tactile-guard.log` | "Now crash the driver." "The app keeps drawing." "Touch is back within 12 milliseconds." |
| 1:09 | An AI agent takes a screenshot, swipes, pinches and draws a star | `host/tactile_mcp.py` driven over MCP | "An AI agent sees the screen and touches it." |
| 1:19 | Build, boot, driver log | `make` with `qcc`, the QNX boot console, `slog2info` | "Built with the QNX SDK. Booted on QNX 8.0. Loaded by QNX's own touch service." |
| 1:26 | | none | "Six bugs the manuals never mentioned. Found on real QNX. Fixed." |
| 1:30 | Ten finger dots gather into the logo | none | the repository address |

## Recording the footage again

```sh
host/make-image.sh ~/qnx-image          # in the SDP environment
host/run-qemu.sh ~/qnx-image/output     # on the host
host/vncrec.py localhost:5900 clip.mp4 --seconds 8 &   # records the QNX display
host/gesture.py pinch
```

Terminal clips are `vhs` tapes that run the real commands; the terminal
screenshots in the README are the same output rendered with `freeze`.
