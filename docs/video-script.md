# Demo video script (2:50)

The Devpost rules ask for a public YouTube video under 3 minutes, with no
copyrighted music. Record at 1920x1080. Use a terminal font of at least 18 pt.

Screen layout for most shots: a VNC viewer showing the QNX display
(`vncviewer localhost:5900`) on the left two thirds, a host terminal on the
right third. There is no QEMU window: the QNX guest draws on Screen's virtual
display and QNX's VNC server shows it.

| Time | Shot | Voice-over |
|---|---|---|
| 0:00–0:12 | The QNX display in the VNC viewer, `fingerpaint` running. On the host: `host/gesture.py pinch`; two coloured trails close in. | "This is QNX 8.0 running in QEMU, and that's a two-finger pinch. Out of the box, a QNX virtual machine can't do this." |
| 0:12–0:30 | Title card: "Tactile — a virtio multitouch driver for QNX 8.0". Then the architecture diagram (`docs/img/architecture.png`). | "QNX runs the touchscreens in cars, hospitals and factories. Teams build those screens in virtual machines first, but QNX guests have no driver for virtio touch input. Tactile is that driver: a Touch DDK driver that takes QEMU's virtio multitouch device into mtouch and Screen." |
| 0:30–0:50 | Guest shell: `slay tactile-guard mtouch; tactile-probe -n 5`, then `host/gesture.py tap` on the host; frames print. Afterwards `start-tactile.sh`. | "First, the device. tactile-probe finds the virtio-input PCI device, maps its registers, sets up a DMA ring, and prints frames: eleven slots, a 32768-wide surface." |
| 0:50–1:15 | `start-tactile.sh`, then `fingerpaint`. Host terminal: `host/gesture.py fingers --count 10`, then `pinch`, `rotate`. Coloured trails appear. | "Now the real thing. mtouch loads libmtouch-virtio.so, and any Screen app gets multitouch. Here are ten fingers at once, a pinch, a rotation, scripted from the host over QEMU's QMP socket." |
| 1:15–1:40 | Code close-up: `recv_thread()` with `InterruptAttachEvent` and `MsgReceivePulse`. Then `cat /dev/tactile/stats`. | "Inside, it's written the QNX way. The interrupt arrives as a pulse on a channel, the kernel keeps the line masked until we're done, and the thread runs at a fixed real-time priority. The driver also publishes its own statistics, including a latency histogram measured with ClockCycles." |
| 1:40–2:00 | Host: `tests/qnx/latency-report.sh`; show its idle and loaded numbers side by side (measured here: mean 58 µs idle, 64 µs with both CPUs 99% busy). | "Load every CPU with busy loops below the driver's priority. Touch still goes straight through: the histogram barely moves. That's what a real-time scheduler buys you." |
| 2:00–2:15 | `slay tactile-guard mtouch; start-tactile.sh fault`, then circles from the host; the driver crashes; `fingerpaint` stays up; `tail /tmp/tactile-guard.log` shows the restart and its time. | "Drivers crash. Here we make it crash on purpose every 300 frames. On a microkernel that's one process: Screen and the app keep running, tactile-guard restarts mtouch, and logs the recovery time in milliseconds." |
| 2:15–2:27 | Split screen: an AI agent's chat on the left, the VNC viewer on the right. The agent calls `screenshot`, then `swipe`; a line appears in `fingerpaint`. | "And because the input is real, an AI agent can use it. Through an MCP server the agent sees the screen and touches it, the same way a finger does." |
| 2:27–2:40 | Terminal: `make test`, `make e2e` passing; GitHub Actions green. | "Every part that isn't a QNX call is tested on every push, including an end-to-end test where QEMU's real touch device feeds our parser in a guest." |
| 2:40–2:50 | Repo URL, "Apache-2.0", codelab link. | "Tactile is open source under Apache 2.0, with a step-by-step codelab. Link below." |

## Checklist before recording

- [ ] `make`, `host/make-image.sh`, `host/run-qemu.sh`: guest up, `tests/qnx/verify-gestures.sh` passes.
- [ ] A VNC viewer is installed and shows the QNX display at `localhost:5900`.
- [ ] `fingerpaint` is running in the guest and shows in the VNC viewer.
- [ ] `gesture.py` reaches the QMP socket (`--qmp /tmp/tactile-qmp.sock`).
- [ ] Save the terminal output of each step to `docs/evidence/` as well.
- [ ] Adjust the voice-over to the numbers you actually measured (recovery
      time, latency histogram under load); do not say more than the logs show.
- [ ] No music, or only music you have the rights to.
- [ ] Under 3:00 after editing; upload as public or unlisted on YouTube.
