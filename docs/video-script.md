# Demo film: shot list (1:33)

The submission video is a 2:34 narrated film (93 s of animated demo plus four face-cam segments, captioned). The Devpost rules ask for a
public video under 3 minutes with no copyrighted music. The music and sounds
are synthesised by [`docs/film/make_audio.py`](film/make_audio.py) from sine
waves and noise. The narration is a synthetic voice generated on the build
machine with Chatterbox, an open-source text-to-speech model; the lines are in
[`docs/film/vo.txt`](film/vo.txt).

What is real and what is drawn:

- **Real recordings.** The QNX display (captured over VNC with
  `host/vncrec.py`), the commands typed in the host terminal and their output,
  the latency and gesture-check terminals, the crash-recovery drawing and the
  MCP agent session. The split-screen demo is one continuous take of five
  `host/gesture.py` commands; only the waits between gestures were shortened.
- **Drawn.** The lines of type, the logo, the coloured finger dots, the glass
  cards and the animated diagram of the touch path. The event text in that
  diagram (an evdev line, a touch frame, a Screen event) shows the real path in
  simplified form; it is not a log capture.
- **Stock photos.** The car, hospital, factory and desk photos in the first
  two shots are from Pexels, used under the Pexels License. They show where
  QNX touchscreens are used in general, not devices running this driver.
  Credits are below.

| Time | Shot | Real footage | Narration |
|---|---|---|---|
| 0:00 | Photos of a car dashboard, a patient monitor and a factory panel land in tilted cards, each touched once | none (stock photos) | "QNX runs the touchscreens in cars, hospitals and factories." |
| 0:05 | A developer's desk beside a QEMU boot console | the QNX 8.0 boot console | "Teams build those screens in a virtual machine, long before the hardware exists." |
| 0:10 | A guest window with one wandering mouse pointer; two touches land and nothing happens; pinch, rotate and "a second finger" are struck through | none | "But a QNX guest in QEMU has no driver for virtio touch. You get one mouse pointer. No pinch. No rotate. No second finger." |
| 0:19 | The logo draws itself | none | "Tactile is the missing driver." |
| 0:22 | Split screen: commands typed on the host on the left, the QNX display drawing each gesture on the right | `gesture.py` circle, three-finger swipe, pinch, rotation, four-finger swipe; `fingerpaint` on QNX 8.0 | "Type a gesture on the host, and it lands on the QNX display. Three fingers. A pinch. A rotation." |
| 0:42 | A count to ten beside ten fingers drawing at once | `gesture.py fingers --count 10` | "Ten fingers at once, each with its own colour." |
| 0:46 | The camera follows one touch from the host through QEMU, the virtqueue and the driver to QNX's touch service, Screen and the app | none (animated diagram) | "Here is the path of one touch. QEMU puts the event in a virtio queue. Tactile reads it, builds a touch frame, and hands it to the QNX touch service. Screen delivers it to the app." |
| 1:02 | Latency report, idle and then with both CPUs busy, beside a count to 67 and then 74 µs | `tests/qnx/latency-report.sh` | "The driver times every frame. Sixty seven microseconds on average. Seventy four, with both processors fully loaded." |
| 1:10 | The driver crashes while the app keeps drawing; the supervisor log; a count to 12 ms | `start-tactile.sh fault`, `fingerpaint`, `/tmp/tactile-guard.log` | "Crash the driver, and touch is back within twelve milliseconds. The app keeps running." |
| 1:16 | An AI agent's tool list beside the agent swiping on the QNX display | `host/tactile_mcp.py` driven over MCP | "An AI agent can use the screen too, through the same driver." |
| 1:22 | The gesture check passes: 97 of 97 frames, 19 touches down and 19 released | `tests/qnx/verify-gestures.sh` | "And every claim is checked on QNX itself." |
| 1:26 | The logo and the repository address | none | "Tactile. Ten fingers for QNX, in a virtual machine." |

Every number on screen comes from the evidence logs in
[`docs/evidence/`](evidence/): latency from `qnx-latency.txt`, recovery from the
guard log (7 to 12 ms over ten crashes), and the frame counts from the gesture
check.

## Photo credits

All from [Pexels](https://www.pexels.com), under the Pexels License.

- Car dashboard: photo by Redyar Rzgar (cropped)
- Patient monitor: photo by CARLOSCRUZ ARTEGRAFIA
- Factory control panel: photo by Freek Wolsink
- Developer's desk: photo by Daniil Komov

Brand names and logos visible in the photos belong to their owners and do not
imply any endorsement of this project.

## Recording the footage again

```sh
host/make-image.sh ~/qnx-image          # in the SDP environment
host/run-qemu.sh ~/qnx-image/output     # on the host
host/vncrec.py localhost:5900 clip.mp4 --seconds 8 &   # records the QNX display
host/gesture.py pinch
```

Terminal clips are `vhs` tapes that run the real commands; the terminal
screenshots in the README are the same output rendered with `freeze`.
