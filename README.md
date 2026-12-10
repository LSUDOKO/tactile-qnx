<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/img/logo-on-dark.svg">
    <img src="docs/img/logo.svg" alt="Tactile" width="340">
  </picture>
</p>

<h3 align="center">A virtio multitouch driver for QNX 8.0</h3>

<p align="center">
  Ten real fingers for a QNX guest in a virtual machine, through QNX's own touch stack.
</p>

<p align="center">
  <a href="https://github.com/LSUDOKO/tactile-qnx/actions/workflows/ci.yml"><img src="https://github.com/LSUDOKO/tactile-qnx/actions/workflows/ci.yml/badge.svg" alt="ci"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Apache--2.0-blue" alt="license"></a>
  <img src="https://img.shields.io/badge/QNX-8.0-orange" alt="QNX 8.0">
  <img src="https://img.shields.io/badge/QNX-Touch%20DDK-orange" alt="Touch DDK">
  <img src="https://img.shields.io/badge/virtio-1.2-4ea1ff" alt="virtio 1.2">
  <img src="https://img.shields.io/badge/MCP-server-3ecf8e" alt="MCP server">
</p>

<p align="center">
  <a href="https://tactile-qnx.adoranto737.workers.dev">Website</a> ·
  <a href="#demo">Demo</a> ·
  <a href="#see-it-work-step-by-step">Step by step</a> ·
  <a href="#how-it-works">Architecture</a> ·
  <a href="#features">Features</a> ·
  <a href="docs/codelab.md">Codelab</a> ·
  <a href="docs/reference.md">Reference</a> ·
  <a href="docs/evidence/">Evidence</a> ·
  <a href="CHANGELOG.md">Changelog</a>
</p>

![Tactile: a virtio multitouch driver for QNX 8.0](docs/img/banner.png)

## About

Tactile is a Touch DDK driver, `libmtouch-virtio.so`, that lets a QNX 8.0
guest use a virtio-input multitouch device such as QEMU's
`-device virtio-multitouch-pci`. Touches reach QNX Screen through the
standard `mtouch` service, so any Screen app gets real multi-finger input
inside a virtual machine: tap, swipe, pinch, rotate, up to ten fingers.

Built for the [QNX Global Hackathon](https://qnx.devpost.com/), Low-level
Software category.

**It runs on QNX 8.0.** Measured in a QEMU guest ([evidence](docs/evidence/)):

| | Result on QNX 8.0 |
|---|---|
| Frames delivered | 97 of 97 in the six-gesture check; 150 of 150 in the drawing below |
| Fingers | up to 10 at once; every finger that went down was released |
| Driver latency (interrupt pulse to `mtouch` hand-off) | mean 67 µs, 99% under 256 µs |
| Same, with both CPUs busy at a lower priority | mean 74 µs, 99% under 256 µs, worst frame 1.1 ms |
| Driver crash (injected) | touch back in 7 to 12 ms after each of 10 crashes; Screen and the app kept running |

## Demo

[![The demo film: a gesture typed on the host draws on the QNX display beside it](docs/img/gif/film-teaser.gif)](docs/video/tactile-demo.mp4)

**[Watch the demo film (93 seconds, narrated)](docs/video/tactile-demo.mp4)**:
the problem, then the fix working: commands typed on the host on one side,
the real QNX 8.0 display drawing each gesture on the other, the path of one
touch through the stack, and the measured latency and crash recovery. The shot
list, what is recorded and what is drawn, and the photo credits are in
[docs/video-script.md](docs/video-script.md). The music is synthesised by
[docs/film/make_audio.py](docs/film/make_audio.py), so the film contains no
third-party music.

![fingerpaint on QNX 8.0, drawn by scripted multi-finger gestures](docs/img/gif/composition.gif)

*QNX 8.0 in QEMU, recorded from the guest's display: a Screen app drawing a
circle, a three-finger swipe, a pinch, a rotation and a four-finger swipe, one
colour per finger, played at twice the speed. Every touch came through QEMU's
virtio device, the Tactile driver, `mtouch` and Screen.*

## How it works

![Tactile architecture, drawn in Excalidraw](docs/img/architecture-excalidraw.png)

*Drawn in Excalidraw. The editable source is
[docs/img/architecture.excalidraw](docs/img/architecture.excalidraw): open it at
[excalidraw.com](https://excalidraw.com) with File, Open.*

One touch, from the host to the app:

1. **Host.** `host/gesture.py` (or the MCP server, for an AI agent) sends
   multitouch frames to QEMU over its QMP socket with `input-send-event`.
2. **QEMU.** The `virtio-multitouch-pci` device turns each frame into evdev
   multitouch events (protocol B) and places them in a virtqueue that lives in
   the guest's memory, then raises an interrupt.
3. **Transport.** In the guest, Tactile has found the device with libpci (or at
   a fixed address for virtio-mmio), mapped its registers, and built the
   virtqueue in DMA memory. The interrupt arrives as a QNX pulse on a channel.
4. **Driver.** The receive thread, at a fixed real-time priority, drains the
   queue, parses the events into touch slots, and hands each complete frame to
   `mtouch` with `mtouch_driver_process_packet()`. It times that path with
   `ClockCycles()`.
5. **QNX touch stack.** `mtouch` scales the coordinates and passes the touches
   to Screen, which delivers `SCREEN_EVENT_MTOUCH_*` events to the app.
6. **Display.** Screen draws on its virtual display, QNX's `vncserv` serves it
   on port 5900, and `host/vncshot.py` takes screenshots of it from the host.

Around that path: `/dev/tactile/stats` (a resource manager inside the driver)
publishes counters and the latency histogram; `tactile-guard` restarts `mtouch`
if the driver process dies and logs how long touch was away.

## See it work, step by step

Every picture below is real output from this repository on QNX 8.0 in QEMU.
Terminal pictures are rendered from the saved command output with
[`freeze`](https://github.com/charmbracelet/freeze); animations are recordings
of the guest's display (`host/vncrec.py`) and of the host terminal
([`vhs`](https://github.com/charmbracelet/vhs)).

### 1. Build with QNX SDP 8.0

```sh
source ~/qnx800/sdp/qnxsdp-env.sh
make
```

Five `qcc` targets, no warnings: the driver, the probe tool, the supervisor,
the verifier and the demo app.

![make with qcc, then the build folder](docs/img/screens/01-build.png)

### 2. Make an image and boot QNX 8.0

```sh
host/make-image.sh ~/qnx-image        # QNX image with Screen, vncserv, mtouch and Tactile
host/run-qemu.sh ~/qnx-image/output   # QEMU with -device virtio-multitouch-pci
```

![QNX 8.0 booting in QEMU](docs/img/gif/term-boot.gif)

<details><summary>The boot log as a still</summary>

![QNX 8.0 boot log](docs/img/screens/02-boot.png)

</details>

### 3. The driver is loaded by QNX's touch service

`mtouch` loads `libmtouch-virtio.so`; the driver finds the device, reports
11 slots on a 32768 x 32768 surface, and is ready a few milliseconds after it
starts. Its receive thread runs at priority 21.

![processes, the driver's ready line in slog2, the mtouch threads](docs/img/screens/03-driver-ready.png)

### 4. Touch the screen from the host

```sh
host/gesture.py fingers --count 10
host/gesture.py pinch
host/gesture.py rotate
host/gesture.py swipe 0.08 0.5 --x2 0.92 --y2 0.5 --fingers 4
```

`fingerpaint`, a Screen app, draws one colour per finger:

| Ten fingers, then a pinch | Pinch |
|---|---|
| ![ten fingers](docs/img/gif/ten-fingers.gif) | ![pinch](docs/img/gif/pinch.gif) |
| **Rotate** | **Four-finger swipe** |
| ![rotate](docs/img/gif/rotate.gif) | ![four-finger swipe](docs/img/gif/swipe-4.gif) |

### 5. Ask the driver what it saw

`/dev/tactile/stats` is a resource manager inside the driver. It counts
interrupts, events and frames and keeps a latency histogram.

![cat /dev/tactile/stats](docs/img/screens/04-stats.png)

### 6. Check every gesture end to end

```sh
tests/qnx/verify-gestures.sh
```

Six gestures go in from the host; the script compares what the Screen app
received with what was sent: fingers per gesture, touches against releases,
frames sent against frames delivered.

![the six-gesture check passing](docs/img/screens/05-verify-gestures.png)

### 7. Measure latency, idle and under load

```sh
tests/qnx/latency-report.sh
```

The driver times each frame from the interrupt pulse to the return of
`mtouch_driver_process_packet()`. The report takes the histogram once on an
idle guest and once with a busy loop on every CPU at a lower priority.

![latency idle and with every CPU busy](docs/img/screens/06-latency.png)

### 8. Crash the driver on purpose

```sh
start-tactile.sh fault      # in the guest: the driver raises SIGSEGV every 300 frames
```

The driver is one process on a microkernel. When it dies, `tactile-guard`
restarts `mtouch`; Screen and the app never stop. In this recording the driver
crashes twice in the middle of a stroke and drawing carries on:

![fingerpaint keeps drawing while the driver is crashed and restarted](docs/img/gif/crash-recovery.gif)

![the guard log: touch back within milliseconds, five times](docs/img/screens/07-recovery.png)

### 9. Let an AI agent use the screen

`host/tactile_mcp.py` is a Model Context Protocol server. Here a client takes
a screenshot, clears the canvas, swipes with two fingers, pinches, draws a
star with `play_script`, takes another screenshot and reads the driver's
statistics:

![an MCP client drawing on the QNX display](docs/img/gif/mcp-agent.gif)

![the JSON-RPC session](docs/img/screens/10-mcp.png)

### 10. Host tests

```sh
make test    # unit tests for everything that is not a QNX call
make e2e     # QEMU's real device against the parser, on virtio-pci and virtio-mmio
```

![make test](docs/img/screens/08-host-tests.png)

![make e2e](docs/img/screens/09-e2e.png)

### QNX licence

Built and run with QNX SDP 8.0 under the free non-commercial licence from
[myQNX](https://www.qnx.com/products/everywhere/). The serial number and
account email are blurred.

![myQNX licence manager: QNX SDP 8.0 developer licence, deployed](docs/img/screens/qnx-licence.png)

## Why

Most QNX systems have a touchscreen: car head units, instrument clusters,
medical displays, industrial panels. Much of their HMI work now happens in a
virtual machine first, because there are never enough target boards. But a
QNX guest in QEMU has no touch driver for virtio-input, so teams test with a
mouse pointer and find gesture bugs on real hardware, late.

Tactile closes that gap with a real driver, not a simulator:

- It speaks the virtio 1.2 transport directly: PCI capabilities, a split
  virtqueue in DMA memory, and an interrupt delivered as a QNX pulse.
- It plugs into QNX's own touch stack (Touch DDK, `mtouch`, Screen), so apps
  need no changes.
- It runs as a normal process on the QNX microkernel. A crash in the driver
  kills one process, which `tactile-guard` restarts while Screen and the app
  keep running. Measured on QNX 8.0: touch is back 7 to 12 ms after a crash.

Three things go beyond a driver:

- **AI agents can use the screen.** `host/tactile_mcp.py` is a Model Context
  Protocol server: an agent takes a screenshot of the guest, then taps,
  swipes and pinches through the real driver path. An AI tester can explore
  a QNX HMI with the same input a person would use.
- **Two transports.** Besides virtio-pci (QEMU on x86) the driver speaks
  virtio-mmio, the form virtio devices take on Arm `virt` machines and in the
  QNX Hypervisor's virtio-input vdev. The mmio transport and the virtqueue
  are proven in CI against QEMU's real device, with no other driver involved.
- **Record on hardware, replay in a VM.** `tactile-verify -o` records a touch
  session from any QNX touch driver, with its timing, as a script that
  `gesture.py --play` replays into a guest. A gesture that broke the HMI on a
  real panel becomes a regression test.

## Features

| Feature | Where |
|---|---|
| Modern virtio-pci transport: capability walk, feature negotiation (`VIRTIO_F_VERSION_1`), queue setup | `src/virtio_pci.c` |
| virtio-mmio transport (version 2) for machines without PCI: `mmio=ADDR,irq=N` | `src/virtio_mmio.c`, `src/osdep_qnx.c` |
| Split virtqueue for a device-writes-only event queue, checked across the 16-bit index wrap | `src/virtq.c` |
| evdev multitouch protocol B parser (`ABS_MT_SLOT`, `TRACKING_ID`, `POSITION_X/Y`, `SYN_REPORT`) | `src/vinput.c` |
| Touch DDK glue: one `mtouch_driver_process_packet()` per frame; slot count and surface size read from the device | `src/mtouch_virtio.c` |
| Interrupt as a pulse (`InterruptAttachEvent` + `MsgReceivePulse`), timer poll as a fallback | `recv_thread()` in `src/mtouch_virtio.c` |
| Real-time receive thread (`SCHED_FIFO`, priority 21, configurable), with a safe fallback if the priority is refused | `mtouch_driver_init()` |
| Pressure, contact size and orientation, advertised to `mtouch` only when the device has those axes; frame sequence ids | `read_surface()`, `get_touch_*()` |
| Event-rate limit (`rate_us=N`, or `mtouch`'s `min_event_interval` through `set_event_rate`): moves are merged, touch and release never wait | `too_soon()`, `drain()` |
| Latency histogram with p50/p99, from interrupt to `process_packet` return, using `ClockCycles()` | `deliver()`, `src/stats.c` |
| Live statistics at `/dev/tactile/stats` (resource manager); `echo reset` clears them | `stats_serve()` in `src/stats.c` |
| In-place recovery when the device asks for a reset, lifting stuck touches first | `recover()`, `vpci_reinit()` |
| Logging through slogger2 (`slog2info`), with a stderr fallback | `src/log.c` |
| Optional kernel trace event per packet for `tracelogger` and the System Profiler (`trace=1`) | `deliver()` |
| Fault injection (`fault=N`) and a supervisor that restarts `mtouch` and measures recovery | `tools/tactile-guard.c` |
| Least-privilege security policy type `mtouch_tactile_t` | `target/secpol-tactile.txt` |
| Panel orientation options (`swap_xy`, `invert_x`, `invert_y`) | `get_coords()` |
| Device probe tool, an mtouch event verifier, and a finger-painting Screen app | `tools/`, `apps/fingerpaint.c` |
| One command to a ready QNX image: Screen on its virtual display, VNC server, `mtouch` and Tactile started at boot | `host/make-image.sh` |
| Screenshots of the QNX display from the host, no dependencies | `host/vncshot.py` |
| Recordings of the QNX display to mp4 at real speed (needs ffmpeg) | `host/vncrec.py` |
| Scripted gestures over QMP: tap, swipe, pinch, rotate, ten fingers, circle; JSON gesture scripts with `--play`, `--save`, `--repeat` | `host/gesture.py`, `host/gestures/` |
| MCP server for AI agents: `screenshot`, `tap`, `long_press`, `swipe`, `pinch`, `rotate`, `play_script`, `driver_stats` | `host/tactile_mcp.py` |
| Session recording from `mtouch`'s event stream, replayed with its original timing | `tools/tactile-verify.c -o`, `gesture.py --play` |
| Latency report: idle against loaded, saved as evidence | `tests/qnx/latency-report.sh` |
| One-archive packaging (`make dist`) | `Makefile` |
| Landing page with a canvas you can draw on with several fingers, served from Cloudflare | `site/`, `wrangler.jsonc` |

Every option, the stats format, logging, tracing and the tools are described
in [docs/reference.md](docs/reference.md). Changes are in
[CHANGELOG.md](CHANGELOG.md).

## Judging criteria at a glance

| Criterion | What to look at |
|---|---|
| **Technological implementation** | A complete driver on QNX 8.0 APIs: libpci, `mmap_device_memory()`, DMA memory from `mmap(MAP_PHYS\|MAP_ANON)` and `mem_offset64()`, `InterruptAttachEvent()` with pulses, `ClockCycles()`, a resource manager with read and write handlers, slogger2, kernel trace events, the Touch DDK with its optional callbacks, Screen. Two transports, virtio-pci and virtio-mmio. It builds with QNX SDP 8.0 and runs on QNX 8.0 in QEMU: 97 of 97 frames in the gesture check, about 70 µs mean latency, recovery from a crash in 7 to 12 ms. Every non-QNX piece is unit-tested on the host; in CI the parser, the virtqueue and the whole mmio transport run against QEMU's real device. See [Evidence of QNX use](#evidence-of-qnx-use) and [Testing](#testing). |
| **Design** | Drop-in: install, write one `mtouch` config line (`driver = virtio`), and every Screen app gets multitouch. Ships with a probe tool, a stats file, system logging, a supervisor, a security policy, a QEMU launcher, a gesture player with scripts, session recording and replay, an MCP server for AI agents, a demo app, a reference guide and a codelab. |
| **Potential impact** | Touch HMIs are QNX's core market (automotive, medical, industrial). Tactile lets those teams build and test multitouch HMIs in QEMU and in CI, before boards exist, replay touch sessions recorded on real panels, and let AI testers operate the HMI. The mmio transport targets QNX guests on Arm and on the QNX Hypervisor, where the documented guest driver is Linux's. QNX's process isolation and fixed-priority scheduling are what make the driver restartable and its latency bounded under load, and both are measured: a mean latency that moves from 67 to 74 µs with every CPU busy, and touch back 7 to 12 ms after a crash. |
| **Innovation and AI** | We found no public virtio-input touch driver for QNX 8.0. An MCP server turns the driver into hands and eyes for AI agents: screenshot, then touch, through the same path as a finger. Tactile treats the driver as an untrusted process: measured latency, a live stats endpoint, injected faults with timed recovery, self-repair after a device reset, and a policy that grants only what it uses, following the driver-isolation research below. |

## Evidence of QNX use

| QNX 8.0 API or service | Used in |
|---|---|
| Touch DDK: `mtouch_driver_attach()`, `mtouch_driver_process_packet()`, `mtouch_driver_detach()`, callback table | `src/mtouch_virtio.c` |
| Touch DDK optional callbacks and capabilities: `get_touch_pressure/width/height/orientation`, `get_seq_id`, `set_event_rate` (`MTOUCH_CAPABILITIES_PRESSURE`, `_WIDTH`, `_HEIGHT`, `_ORIENTATION`, `_SEQ_ID`, `_RATE_SET`) | `src/mtouch_virtio.c` |
| `mtouch` service and its config file (`begin mtouch`, `driver = virtio`) | `target/mtouch-tactile.conf` |
| Touch scaling config (`WxH:mode=scale`) | `target/scaling-tactile.conf` |
| libpci: `pci_device_find()`, `pci_device_attach()`, `pci_device_read_ba()`, `pci_device_read_irq()`, `pci_device_cfg_rd8/32()`, `pci_device_write_cmd()` | `src/virtio_pci.c` |
| `mmap_device_memory()` for the BARs and the mmio registers; `mmap(MAP_PHYS\|MAP_ANON)` + `mem_offset64()` for the virtqueue | `src/virtio_pci.c`, `src/osdep_qnx.c` |
| `ThreadCtl(_NTO_TCTL_IO)`, `InterruptAttachEvent(_NTO_INTR_FLAGS_TRK_MSK)`, `InterruptUnmask()` | `recv_thread()` |
| Pulses: `ChannelCreate()`, `SIGEV_PULSE_INIT`, `MsgRegisterEvent()`, `MsgReceivePulse()`, `timer_create()` | `recv_thread()` |
| `ClockCycles()` and `SYSPAGE_ENTRY(qtime)->cycles_per_sec` | `src/mtouch_virtio.c` |
| Resource manager: `dispatch_create()`, `resmgr_attach()`, `iofunc_*`, read and write handlers (`resmgr_msgget()`) | `src/stats.c` |
| slogger2: `slog2_register()`, `slog2f()`, severities | `src/log.c` |
| Kernel tracing: `trace_logi()` user events (`_NTO_TRACE_USERFIRST`) | `deliver()` in `src/mtouch_virtio.c` |
| Screen: `SCREEN_EVENT_MTOUCH_TOUCH/MOVE/RELEASE`, `SCREEN_PROPERTY_TOUCH_ID` | `apps/fingerpaint.c` |
| `/dev/mtouch/touch_display0` and `mtouch_event_t` (`mtouch -r`) | `tools/tactile-verify.c` |
| Security policy (`secpolcompile`, `on -T`); abilities `io`, `interrupt`, `mem_phys`, `pathspace`, `public_channel`, `priority` | `target/secpol-tactile.txt` |
| `on -p` priorities for the load test | `target/load.sh` |

## Repository layout

```
src/      the driver: transport, virtqueue, parser, Touch DDK glue, stats
tools/    tactile-probe (device check), tactile-guard (supervisor), tactile-verify (mtouch reader)
apps/     fingerpaint, a Screen app with one trail per finger
target/   files for the QNX guest: mtouch and scaling config, policy, start/load/install scripts
host/     make-image.sh and run-qemu.sh (build and boot the QNX image), gesture.py (QMP gesture
          player), tactile_mcp.py (MCP server), vncshot.py and vncrec.py (pictures of the display)
tests/    host unit tests, QNX header stand-ins, the QEMU end-to-end test, checks for a QNX guest
docs/     codelab, reference, brand notes, evidence logs, the demo film and its shot list
docs/img/ logo, banner, Excalidraw architecture, terminal screenshots (screens/), animations (gif/)
```

## Build

Needs QNX SDP 8.0 (free non-commercial licence from myQNX) on Linux, plus one
package from the QNX Software Center that the base install lacks:
**QNX SDP 8.0 Screen Device Input Utilities** (the `mtouch` service).

```sh
source ~/qnx800/qnxsdp-env.sh    # wherever your SDP is installed
make                      # x86_64; ARCH=aarch64le for Arm
ls build/x86_64/          # libmtouch-virtio.so tactile-probe tactile-guard tactile-verify fingerpaint
```

## Run in QEMU

```sh
host/make-image.sh ~/qnx-image          # a QNX image with touch ready at boot (run where the SDP is set up)
host/run-qemu.sh ~/qnx-image/output     # boot it with a virtio multitouch device
```

`make-image.sh` builds a QNX 8.0 image that starts Screen, QNX's VNC server,
`mtouch` and Tactile at boot. Then, from another terminal on the host:

```sh
host/gesture.py pinch                           # scripted gestures over QEMU's QMP socket
host/gesture.py fingers --count 10
host/vncshot.py localhost:5900 screen.png       # a picture of the QNX display
vncviewer localhost:5900                        # or watch it live in any VNC viewer
ssh -p 2222 root@localhost                      # a shell in the guest
```

In the guest:

```sh
fingerpaint &               # draw with several fingers
cat /dev/tactile/stats      # frames, interrupts, latency histogram
tactile-probe -n 5          # raw device check (stop mtouch first: slay tactile-guard mtouch)
```

**Why VNC and not the QEMU window:** QNX SDP 8.0 has no VirtIO display driver
in the free licence's package list, so `mkqnximage --graphics=yes` cannot be
used on QEMU. Screen has a software renderer and a virtual display that need
no display hardware, and QNX ships a VNC server for Screen, so the image uses
those. Touch input is unaffected: it comes from the virtio device.

To change the driver and try again without rebuilding the image, copy the new
build in and install it under `/data/tactile`, which takes precedence:

```sh
ssh -p 2222 root@localhost mkdir -p /data/tmp-tactile
scp -P 2222 -r build/x86_64 target/* root@localhost:/data/tmp-tactile/
ssh -p 2222 root@localhost 'sh /data/tmp-tactile/install.sh /data/tmp-tactile; slay tactile-guard mtouch; start-tactile.sh'
```

Let an AI agent drive the guest: register the MCP server with your client
(for Claude Code, in `.mcp.json`), then ask it to explore the screen.

```json
{"mcpServers": {"tactile": {"command": "python3",
  "args": ["host/tactile_mcp.py", "--qmp", "/tmp/tactile-qmp.sock", "--vnc", "localhost:5900"]}}}
```

![A canvas drawn on QNX 8.0 through MCP tool calls](docs/img/qnx-mcp-agent.png)

*Drawn on QNX 8.0 through the MCP server: a five-finger clear, a two-finger
swipe and a pinch, with a `screenshot` call before and after.*

Record a session and replay it:

```sh
tactile-verify -o /data/session.json -s 1280x768 -t 60    # in the guest, or on a real target
host/gesture.py --play session.json                        # on the host, into any guest
```

On a machine without PCI, give the device's address instead of an index:
`options = mmio=0x1c0f0000,irq=45` (the `loc` and `intr` of a QNX Hypervisor
`vdev virtio-input`, or a slot of QEMU's Arm `virt` machine started with
`-global virtio-mmio.force-legacy=false`). This path is tested against QEMU on
x86 `microvm`, not yet on Arm or on the QNX Hypervisor.

Checks to run on the host while the guest is up:

```sh
tests/qnx/verify-gestures.sh     # six gestures: finger counts, releases and frame counts
tests/qnx/latency-report.sh      # driver latency idle, then with every CPU busy
```

Crash recovery: in the guest, `slay tactile-guard mtouch; start-tactile.sh fault`
makes the driver crash every 300 frames; `/tmp/tactile-guard.log` records
each restart and how long touch was away.

### Driver options

Set in the `options =` line of `/data/tactile/etc/mtouch-tactile.conf`, comma separated:

| Option | Default | Meaning |
|---|---|---|
| `index=N` | 0 | which virtio-input touch device to use (PCI) |
| `mmio=ADDR`, `irq=N` | off | use the virtio-mmio device at this address; without `irq` it polls |
| `prio=N` | 21 | receive thread priority (`SCHED_FIFO`) |
| `poll=MS` | off | poll every MS ms instead of waiting for the interrupt |
| `stats=PATH` | `/dev/tactile/stats` | stats file path, or `none` |
| `swap_xy=1`, `invert_x=1`, `invert_y=1` | off | rotated or mirrored panel |
| `rate_us=N` | off | at most one move frame every N microseconds |
| `trace=1` | off | one kernel trace event per packet |
| `fault=N` | off | crash after N frames (recovery demo) |
| `verbose=1` | off | log every frame to slogger2 |

Details: [docs/reference.md](docs/reference.md).

## Testing

These run on any Linux host, and in CI on every push:

```sh
make test        # unit tests with ASan and UBSan
make check-qnx   # type-check every QNX source against header stand-ins
make e2e         # QEMU end-to-end (needs qemu-system-x86_64)
```

| Test | What it proves |
|---|---|
| `tests/test_vinput.c` | the protocol B parser: slots, lifts, out-of-range slots, frame boundaries, pressure/size/orientation, release-all after a reset |
| `tests/test_virtq.c` | the virtqueue against a simulated device, 200 000 events across the 16-bit index wrap |
| `tests/test_driver.c` | the real `mtouch_virtio.c` against a fake QNX kernel, PCI and Touch DDK: options, attach parameters, packets, interrupt and poll paths, stats with percentiles and reset, slogger2 and its fallback, optional axes read back through the callbacks, the event-rate limit, recovery from a device reset, trace events, orientation, and that `fault=2` crashes |
| `tests/test_guard.sh` | `tactile-guard` restarts a crashing child and reports recovery times |
| `host/gesture.py --unit`, `--self-test` | gesture encoding, gesture scripts and timing, and that QEMU accepts every gesture and shipped script |
| `host/tactile_mcp.py --unit`, `--self-test` | the MCP protocol, input validation, and every tool against a real QEMU, including a PNG screenshot |
| `tests/test_record.py` | `tactile-verify -o` on synthetic `mtouch` events: the recorded script replays as the same touches |
| `tests/e2e/run.py`, pass 1 | QEMU's `virtio-multitouch-pci` feeding a Linux guest that runs our `src/vinput.c`: six gestures, every frame counted and its geometry checked |
| `tests/e2e/run.py`, pass 2 | our own `src/virtio_mmio.c` and `src/virtq.c` driving QEMU's `virtio-multitouch-device` on `microvm` with no kernel driver: reset, feature negotiation, queue setup, close and re-open, then the same six gestures |

Latest end-to-end run ([full log](docs/evidence/e2e-linux-guest.txt)):

```
e2e[virtio-pci]: guest name='QEMU Virtio MultiTouch' slots=11 (accel=kvm)
  PASS  tap             sent   2 frames, guest parsed   2, max fingers 1
  PASS  swipe-3-finger  sent  22 frames, guest parsed  22, max fingers 3
  PASS  pinch           sent  22 frames, guest parsed  22, max fingers 2
  PASS  rotate          sent  22 frames, guest parsed  22, max fingers 2
  PASS  ten-fingers     sent   7 frames, guest parsed   7, max fingers 10
  PASS  circle          sent  50 frames, guest parsed  50, max fingers 1
e2e[virtio-mmio]: guest name='QEMU Virtio MultiTouch' slots=11 xmax=32767 queue=64 transport=virtio-mmio@0xfeb00e00 (accel=kvm)
  PASS  tap             sent   2 frames, guest parsed   2, max fingers 1
  PASS  swipe-3-finger  sent  22 frames, guest parsed  22, max fingers 3
  PASS  pinch           sent  22 frames, guest parsed  22, max fingers 2
  PASS  rotate          sent  22 frames, guest parsed  22, max fingers 2
  PASS  ten-fingers     sent   7 frames, guest parsed   7, max fingers 10
  PASS  circle          sent  50 frames, guest parsed  50, max fingers 1
e2e: all scenarios passed
```

### On QNX 8.0

Run against a QNX 8.0 guest in QEMU (KVM, 2 CPUs). The logs are in
[docs/evidence/](docs/evidence/).

| Check | Result | Log |
|---|---|---|
| Build with QNX SDP 8.0 (`qcc` 12.2.0), no warnings | pass | [qnx-build.txt](docs/evidence/qnx-build.txt) |
| `tactile-probe`: PCI, DMA queue, interrupt as a pulse | 53 of 53 frames, 10 fingers | [qnx-probe.txt](docs/evidence/qnx-probe.txt) |
| Driver inside `mtouch`, receive thread at priority 21 FIFO, stats file, slogger2 | 150 of 150 frames; app saw 12 touches, 280 moves, 12 releases, as sent | [qnx-mtouch.txt](docs/evidence/qnx-mtouch.txt) |
| `tests/qnx/verify-gestures.sh` | fingers per gesture 1 3 2 2 10 1, 19 down and 19 released, 97 of 97 frames | [qnx-verify-gestures.txt](docs/evidence/qnx-verify-gestures.txt) |
| `tests/qnx/latency-report.sh` | idle: mean 67.1 µs, p99 < 256 µs. Both CPUs 98% busy: mean 73.6 µs, p99 < 256 µs, max 1138.5 µs. Numbers move between runs, because the guest shares the host with everything else: three runs on one boot gave 61 to 67 µs idle and 69 to 122 µs loaded, the highest while the host was recording video | [qnx-latency.txt](docs/evidence/qnx-latency.txt) |
| Crash recovery (`fault=300`) | 10 crashes, touch back in 6.7 to 12.0 ms; Screen and `fingerpaint` kept running | [qnx-recovery.txt](docs/evidence/qnx-recovery.txt) |
| Event-rate limit (`rate_us=50000`) | 160 moves became 54; all 4 touches and 4 releases arrived | checked by hand |
| MCP server: `screenshot` (VNC), touch tools, `driver_stats` | all worked against the guest | picture above |

Not yet run on QNX: the virtio-mmio transport (proven against QEMU's device
in the Linux guest test only; not on Arm or the QNX Hypervisor), the
pressure, size and orientation axes (QEMU's device does not have them),
recovery from a device reset, the security policy, and reading the trace
events with `tracelogger`.

### What running on QNX taught us

The header stand-ins used for host tests were written from the documentation.
The first runs on QNX 8.0 found six things the documentation did not say, each
pinned down with a core dump and `gdb`, fixed, and now covered by a test or a
comment in the code:

1. **`mtouch` overrides `iofunc_ocb_calloc()`.** The `mtouch` executable
   defines its own OCB allocator for its `/dev/mtouch` files. A driver is a
   library inside that process, so our stats file's first open ran `mtouch`'s
   allocator on our attribute structure and crashed. Fix: our own allocator,
   set through the mount structure (`src/stats.c`).
2. **`get_seq_id()` is called with no packet.** The first touch crashed in the
   callback. Fix: take the counter from the device handle.
3. **Sequence ids must differ per event, not per frame.** The header says
   "incremented continuously"; one id per frame is not that.
4. **`mtouch_driver_params_t` has more fields than documented.** Ours was not
   zeroed. Fix: `= { 0 }`.
5. **`mtouch` puts itself in the background.** The supervisor saw an exit and
   would have restarted it forever. Fix: `tactile-guard -d` follows the stats
   path, not the launcher.
6. **A close event is not always your window.** When the driver process dies,
   Screen tells apps the input device closed. `fingerpaint` treated that as
   its own window closing and quit, which made a driver crash look like it
   took the app down. Fix: check the object type.

One limit remains in `mtouch`'s raw event file (`mtouch -r`): for a packet
with three or more fingers it repeats the second finger's event in place of
the later ones. The driver reports every finger and Screen apps receive them
all, so `tests/qnx/verify-gestures.sh` checks fingers through a Screen app.

## Research behind the design

The driver-as-a-restartable-process design, the fault injection and the
recovery measurement follow the driver-isolation literature. The choice of
virtio follows work on virtualised automotive and embedded systems.

Driver isolation and recovery:

1. [Improving the reliability of commodity operating systems](https://consensus.app/papers/details/w:cee96c57-fbda-4193-826e-3149f774399e/?utm_source=claude_desktop) (Swift et al., 2003, SOSP). Nooks: most OS crashes come from drivers, so isolate them.
2. [Recovering device drivers](https://consensus.app/papers/details/w:7ff7157a-7ff1-4cb3-bb79-35c2daffc979/?utm_source=claude_desktop) (Swift et al., 2006, ACM TOCS). Restart a failed driver without the applications noticing.
3. [Reorganizing UNIX for Reliability](https://consensus.app/papers/details/w:8882f647-a67a-4e8a-a5b6-8aa97e6ae2b4/?utm_source=claude_desktop) (Herder et al., 2006). Drivers as user-mode processes on a microkernel.
4. [A Lightweight Method for Building Reliable Operating Systems Despite Unreliable Device Drivers](https://consensus.app/papers/details/w:c0d96a8f-9e2a-4134-b58f-d7c3e3b19313/?utm_source=claude_desktop) (technical report, 2006).
5. [Fault isolation for device drivers](https://consensus.app/papers/details/w:baadd480-47cf-4302-a7f4-b0c4b998efad/?utm_source=claude_desktop) (Herder et al., 2009, DSN). Fault-injection campaigns against isolated drivers.
6. [A Framework for Self-Healing Device Drivers](https://consensus.app/papers/details/w:f991e684-5fbc-457e-afce-b72f993e921f/?utm_source=claude_desktop) (Ishikawa et al., 2008).
7. [Fine-grained fault tolerance using device checkpoints](https://consensus.app/papers/details/w:1611c384-a4a7-4d90-8f8b-9ada62970cd6/?utm_source=claude_desktop) (Kadav et al., 2013, ASPLOS).
8. [RedLeaf: Isolation and Communication in a Safe Operating System](https://consensus.app/papers/details/w:2e43cdea-fbc8-4815-a174-c1b122be92b6/?utm_source=claude_desktop) (Narayanan et al., 2022).

Virtualisation in automotive and embedded systems:

9. [State-of-the-art virtualisation technologies for the centralised automotive E/E architecture](https://consensus.app/papers/details/w:1605aa7d-694e-4dd7-a01b-75cbbb921e64/?utm_source=claude_desktop) (Guo et al., 2025).
10. [Virtualization Technology for Dependable Embedded Systems: A Survey for Transportation and Industrial Domains](https://consensus.app/papers/details/w:c34273d0-5042-4597-b518-5255243a703a/?utm_source=claude_desktop) (Perez-Cerrolaza et al., 2025, ACM Computing Surveys).
11. [A Comprehensive Survey on the Use of Hypervisors in Safety-Critical Systems](https://consensus.app/papers/details/w:f5c31c89-77ca-42d0-848d-b05cf5f49351/?utm_source=claude_desktop) (Lozano et al., 2023, IEEE Access).
12. [Towards Virtual Networking for a Time-Triggered Hypervisor](https://consensus.app/papers/details/w:deb8eed1-d747-45e5-ba54-3c3dc129daaf/?utm_source=claude_desktop) (Ruh et al., 2026). Predictable latency over virtio.
13. [Infrastrutura VirtIO para um hypervisor de partições estáticas](https://consensus.app/papers/details/w:10692bb4-decf-47f9-9881-6c86b75ecdc2/?utm_source=claude_desktop) (Ribeiro, 2023). virtio front-ends for a static partitioning hypervisor.
14. [TZ-VirtIO: Enabling Standardized Inter-Partition Communication in a TrustZone-Assisted Hypervisor](https://consensus.app/papers/details/w:bd3e9765-02c5-4b2d-b726-04c0f9bc7fcc/?utm_source=claude_desktop) (Oliveira et al., 2018, ISIE).

Touch latency, which is why the driver measures its own share and runs at a
real-time priority:

15. [Designing for low-latency direct-touch input](https://consensus.app/papers/details/w:d20241c6-6063-4bb4-9a8b-444db931910d/?utm_source=claude_desktop) (Ng et al., 2012, UIST). Typical touch systems took 50 to 200 ms; users preferred lower latency, and improvement stayed noticeable well below 10 ms.
16. [The effects of latency and motion blur on touch screen user experience](https://consensus.app/papers/details/w:52224dfa-0073-49fc-a23e-9ea75cb1195f/?utm_source=claude_desktop) (Ng et al., 2014, Journal of the Society for Information Display).
17. [Towards the Temporally Perfect Virtual Button](https://consensus.app/papers/details/w:a7d85a09-5207-4b03-9995-d5f6dc969c47/?utm_source=claude_desktop) (Kaaresoja et al., 2014, ACM Transactions on Applied Perception). Recommends visual feedback within 30 to 85 ms of the touch.
18. [User-Acceptance of Latency in Touch Interactions](https://consensus.app/papers/details/w:586ebcea-5f35-4724-a456-de4d224089d3/?utm_source=claude_desktop) (Ritter et al., 2015). Dragging tolerates less delay than tapping.
19. [Measuring the Drag Latency of Touchscreen Displays for Human-in-the-Loop Simulator Experiments](https://consensus.app/papers/details/w:afc2e354-b585-4d2b-aaf7-7855cbf68816/?utm_source=claude_desktop) (Vrouwenvelder et al., 2021, AIAA SciTech). Why latency has to be measured, not assumed.

Specifications: [Virtio 1.2](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html)
(§4.1 PCI transport, §2.7 split virtqueues, §5.8 input device), the Linux
[multitouch protocol](https://www.kernel.org/doc/html/latest/input/multi-touch-protocol.html),
and the [QNX 8.0 documentation](https://www.qnx.com/developers/docs/8.0/) for the
Touch DDK, `mtouch`, libpci, interrupts, slogger2, tracing and security policies.

Paper links found with Consensus. Upgrade to Consensus Pro to include more data like study design and key takeaways for every result.: https://consensus.app/pricing/?utm_source=claude_desktop

## License

Apache-2.0. See [LICENSE](LICENSE). QNX and Screen are trademarks of
BlackBerry Limited; this project is not affiliated with BlackBerry.
