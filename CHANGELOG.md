# Changelog

## Unreleased

README restructure for the final submission. No code changes.

- Removed the six static architecture PNG/SVG diagrams added in 0.7.0; the architecture
  section is now six live Mermaid diagrams GitHub renders (system, driver internals,
  touch sequence, virtio transport + virtqueue, crash recovery, testing pipeline).
  The hand-drawn Excalidraw architecture stays.
- Step-by-step now mirrors the film: host/finger gestures on the left, the QNX 8.0
  display on the right, with three GIFs cut from the final film
  (`film-problem-hand.gif`, `film-split-gestures.gif`, `film-ten-fingers.gif`).
- The myQNX licence screenshot is also shown up front, with the measured results.

## 0.8.0

Touch HMI regression lab.

- `host/tactile_lab.py`: boots QNX guests (or attaches to running ones), replays gesture cases
  through the driver, and checks frames, touches and releases, finger count, positions, the
  screen against a golden screenshot, and a latency budget. JUnit and Markdown reports, exit
  status 1 on failure. `--guests N` shares cases across parallel guests; `--inject` restarts
  the driver with wrong options or an injected crash to prove the gate fails.
- `tests/lab/`: eight cases and their golden screenshots recorded on QNX 8.0, plus one saved by
  an MCP session.
- MCP server 0.7.0: `save_test` writes the agent's touches as a lab case.
- `host/run-qemu.sh`: `TACTILE_SNAPSHOT=1` (QEMU `-snapshot`) and `TACTILE_MEM`.
- Evidence in `docs/evidence/lab/`: stock driver 9/9 on two guests; `invert_x=1`, `rate_us=100000`
  and `fault=40` each caught; an MCP session replayed, then caught with `swap_xy=1`.
- README, Devpost text, codelab (step 12) and reference cover the lab.

## 0.7.0

Submission-grade README: rendered architectures and judging proof maps. No code changes.

- Six rendered architecture diagrams (`docs/img/arch-{system,driver-internals,touch-sequence,virtio-transport,recovery,testing-ci}.{svg,png}`),
  each zooming into the previous, plus the Excalidraw drawing kept as the editable original.
- The same architecture as live Mermaid blocks (flowchart, sequence, recovery) that GitHub renders.
- New README sections: contents, quickstart, at-a-glance, features in depth, QNX in depth
  (exactly how/why each QNX technology is used), threading/priority/timing model, wire
  formats, security model, judge's verification checklist, troubleshooting, honest known
  limits, roadmap, Devpost submission checklist, complete repository tree.
- All pre-existing README content, screenshots, GIFs, evidence tables and research kept.

## 0.6.0

Brand, proof and the demo film.

- Logo, banner and brand notes (`docs/img/logo*.svg`, `docs/img/banner.png`, `docs/brand.md`).
- Architecture drawn in Excalidraw, with its editable source (`docs/img/architecture.excalidraw`).
- README: a step-by-step walk-through with terminal screenshots (made with `freeze`), animations of
  the real gestures, the crash recovery, the AI agent and the boot, and the myQNX licence page.
- `host/vncrec.py`: records the QNX display to an mp4 over VNC at real speed. `host/vncshot.py`
  shares its connection code.
- The demo film (`docs/video/tactile-demo.mp4`), its shot list (`docs/video-script.md`) and the
  script that synthesises its soundtrack (`docs/film/make_audio.py`).
- `fingerpaint` draws every waiting event before it posts the window. Posting after each event let
  Screen's queue back up, and with several fingers moving every 16 ms the app missed touches and
  releases.
- `tests/qnx/latency-report.sh` finds `load.sh` on the image built by `make-image.sh`; before, the
  report stopped after the idle block.
- The MCP server reports its real version.
- Measured numbers updated to the saved run: 67 µs idle, 74 µs with both CPUs 98% busy, recovery
  from a crash in 7 to 12 ms.

## 0.5.0

First release that has run on QNX 8.0. Built with QNX SDP 8.0 and tested in a
QEMU guest; logs in `docs/evidence/`.

Fixed (each found on QNX with a core dump)
- Stats file: own OCB allocation. `mtouch` overrides `iofunc_ocb_calloc()`,
  and the first open of `/dev/tactile/stats` crashed `mtouch`.
- `get_seq_id`: the library passes no packet; the first touch crashed.
- Sequence ids are now one per event, rising.
- `mtouch_driver_params_t` is zeroed; it has undocumented fields.
- `fingerpaint` no longer quits when the touch device closes (a driver crash
  used to take the app down with it).
- PCI command bits are defined locally; `<pci/pci.h>` does not name them.
- `load.sh` counts CPUs correctly.

Added
- `host/make-image.sh`: a QNX image with Screen's virtual display, `vncserv`,
  `mtouch` and Tactile started at boot.
- `host/vncshot.py`: a PNG of the QNX display from its VNC server.
- `tactile-guard -d` for commands that put themselves in the background.
- MCP server `--vnc`: screenshots from the guest's VNC server.
- `tests/qnx/verify-gestures.sh` checks through a Screen app.

Changed
- `host/run-qemu.sh` uses no QEMU display by default and forwards VNC.

## 0.4.0

Added
- `host/tactile_mcp.py`: a Model Context Protocol server. AI agents take a
  screenshot of the guest and tap, swipe, pinch or play scripts through the
  driver.
- virtio-mmio transport, version 2 (`mmio=ADDR,irq=N`), for Arm `virt`
  machines and QNX Hypervisor vdevs. `tactile-probe -m ADDR`.
- Second end-to-end pass: the mmio transport and the virtqueue run against
  QEMU's real device on `microvm`, with no kernel driver.
- `tactile-verify -o`: record a touch session as a gesture script with its
  timing; `gesture.py --play` replays the timing.
- `tests/qnx/latency-report.sh`.

Changed
- The virtio-input config read is shared by both transports (`vi_cfg_read`).

## 0.3.0

Added
- Pressure, contact size and orientation: reported to `mtouch` when the
  device has those axes, detected from the device config at start.
- Frame sequence ids (`MTOUCH_CAPABILITIES_SEQ_ID`).
- Event-rate limit (`rate_us=N`, and the Touch DDK `set_event_rate`
  callback): move frames inside the interval are merged; touch and release
  are never delayed.
- In-place recovery from `DEVICE_NEEDS_RESET`, lifting stuck touches first.
- Logging through slogger2, with a stderr fallback.
- Optional kernel trace event per packet (`trace=1`).
- Stats: p50/p99 latency, `coalesced` and `resets` counters, and
  `echo reset > /dev/tactile/stats`.
- `gesture.py`: JSON gesture scripts with `--play`, `--save`, `--repeat`,
  and two example scripts.
- `tactile-probe` prints the optional axes.
- `make dist`, and `docs/reference.md`.

## 0.2.0

- Full README, codelab and demo video script.
- Target files: `mtouch` and scaling config, security policy, install, start
  and load scripts. Installs under `/data/tactile`.
- `tactile-verify` and `tests/qnx/verify-gestures.sh`.
- Orientation options `swap_xy`, `invert_x`, `invert_y`.
- CI: unit tests, QNX type-check, and the QEMU end-to-end test.
- Architecture diagram.

## 0.1.0

- virtio-pci transport, split virtqueue, protocol B parser, Touch DDK glue.
- Interrupt as a pulse with a poll fallback, real-time receive thread.
- Latency histogram and `/dev/tactile/stats`.
- Fault injection and `tactile-guard`.
- `tactile-probe`, `fingerpaint`, `gesture.py`, host unit tests.
