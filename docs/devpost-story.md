![Tactile: a virtio multitouch driver for QNX 8.0](https://tactile-qnx.adoranto737.workers.dev/docs/img/banner.png)

# Tactile: a virtio multitouch driver for QNX 8.0

Ten real fingers for a QNX guest in a virtual machine, through QNX's own touch stack,
and a regression lab that turns those VMs into a CI gate for touch UIs.

**Code (open source, Apache-2.0):** https://github.com/LSUDOKO/tactile-qnx
**Website:** https://tactile-qnx.adoranto737.workers.dev
**Video (YouTube):** https://youtu.be/oLbOIdEedxE
**Evidence logs from QNX 8.0:** https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence
**Codelab:** https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/codelab.md

## Inspiration

QNX runs touchscreens people trust with their safety: car head units and
instrument clusters (QNX software is in more than 275 million vehicles, by
[Counterpoint Research's count](https://www.automotiveworld.com/news/qnx-software-now-embedded-in-275-million-vehicles/)), infusion pumps and patient monitors
([QNX](https://www.qnx.com/news/pr_4877_1.html)), industrial control panels. Testing those touch HMIs waits for
hardware: a panel, a board and a person, or a scarce hardware-in-the-loop
bench late in the project. QNX says development "has been tied to the
availability of final production hardware" ([QNX](https://qnx.software/en/software/technologies/cloud-enablement/virtual-targets)) and now offers QNX
in the cloud for CI because teams are "constrained by hardware availability"
([QNX Accelerate](https://qnx.software/en/software/products-and-solutions/qnx-accelerate)). But a QNX 8.0 guest in QEMU has no driver for
virtio touch input, so a VM gets a mouse pointer and never a second finger.
We wanted every commit to get real multi-finger HMI tests in a VM, through a
real driver in QNX's own touch stack.

## What it does

Tactile is `libmtouch-virtio.so`, a Touch DDK driver. QNX's `mtouch` service
loads it, it takes events from QEMU's `virtio-multitouch-pci` device, and every
Screen app gets multitouch: tap, swipe, pinch, rotate, up to ten fingers.

Around the driver:

- **A touch HMI regression lab.** `host/tactile_lab.py` boots QNX guests (one
  or several in parallel), replays multi-finger test cases through the
  driver, and checks what QNX did with them: every frame delivered, a touch
  and a release for every finger, each touch on the right pixel, the screen
  against a golden screenshot, and a latency budget. It writes JUnit and a
  Markdown report and exits non-zero, so it can gate your CI (it needs a QNX
  image, so this repository's public CI runs only its host checks). It can restart the
  driver with a wrong option or an injected crash to prove the gate fails.
- **Measured latency.** The driver times every frame with `ClockCycles()` and
  publishes a histogram at `/dev/tactile/stats`.
- **Crash recovery.** The driver is one process on a microkernel. A supervisor
  restarts it and logs how long touch was away; Screen and the app keep running.
- **Two transports.** virtio-pci, and virtio-mmio for machines without PCI.
- **AI agents can use the screen, and leave tests behind.** An MCP server
  gives an agent `screenshot`, `tap`, `swipe`, `pinch`, `rotate` and
  `play_script` through the real driver path; `save_test` writes the touches
  it sent as a lab case that replays on every commit.
- **Record and replay.** A touch session recorded on any QNX touch driver
  replays into a guest, or a fleet of lab guests, with its timing.

## How we built it

In C against QNX SDP 8.0. The transport walks the PCI capability list with
libpci, maps the registers with `mmap_device_memory()`, and builds a split
virtqueue in DMA memory. The interrupt arrives as a pulse
(`InterruptAttachEvent` and `MsgReceivePulse`) on a thread at a fixed real-time
priority. An evdev protocol B parser turns events into touch slots and hands
each frame to `mtouch_driver_process_packet()`. The stats file is a resource
manager; logging goes through slogger2.

Everything that is not a QNX call is unit-tested on Linux. In CI the parser,
the virtqueue and the whole mmio transport run against QEMU's real device.

## Results on QNX 8.0 in QEMU

| | |
|---|---|
| Gesture check | 97 of 97 frames delivered; every finger that went down was released |
| Latency, idle | mean 67 µs, 99% under 256 µs |
| Latency, both CPUs 98% busy at a lower priority | mean 74 µs, 99% under 256 µs, worst frame 1.1 ms |
| Injected driver crash | touch back in 7 to 12 ms, ten times in a row |

The regression lab, on QNX 8.0 in QEMU:

| | |
|---|---|
| Stock driver, 2 guests booted by the lab | 9 of 9 cases pass: every frame delivered, positions within 1.3 px, every screen matches its golden ([report](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/pass-2-guests/report.md)) |
| Mirrored panel (`invert_x=1`) | 7 of 8 cases fail, touches up to 897 px off ([report](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/broken-invert-x/report.md)) |
| Over-aggressive rate limit (`rate_us=100000`) | 6 of 8 cases fail on frames delivered ([report](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/broken-rate-limit/report.md)) |
| Driver crash mid-gesture (`fault=40`) | the case it hit fails: the app saw 3 of 5 releases, two fingers stayed down; touch was back in 22.3 ms and the other 8 cases pass ([report](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/fault-injection/report.md)) |
| MCP session saved with `save_test` | the saved case passes, and fails with `swap_xy=1` ([logs](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/mcp-to-lab/)) |

The lab runs were on a heavily loaded host (load average 21 to 59 on 16
CPUs), so their latency figures show the driver in a starved guest; the
dedicated measurements above show its cost on a quiet one.

The logs are in `docs/evidence/`.

## Challenges we ran into

The first run on real QNX found six bugs that the documentation did not warn
about. Each was found from a core dump with `ntox86_64-gdb`:

- `mtouch` overrides `iofunc_ocb_calloc()`, so the first open of our stats file crashed it.
- The library calls `get_seq_id` with no packet.
- `mtouch_driver_params_t` has fields the documentation does not list.
- Screen tells apps that an input device closed when the driver process dies; our app quit on it.
- QNX SDP 8.0 has no VirtIO display driver under the free licence, so the image
  uses Screen's virtual display and QNX's VNC server.
- `mtouch` daemonises itself, which a naive supervisor reads as a crash.
- The lab's first fault-injection run failed cases whose touches the app had
  drawn: the guest's small `/data` was already nearly full, the crash's core
  dump filled it, and the app's log silently stopped. The lab now keeps its
  guest-side files in RAM (`/dev/shmem`).
- Screenshots over a fresh VNC connection could be seconds old on QNX 8.0;
  the lab keeps one connection open and waits for two identical frames.

## Accomplishments that we're proud of

It runs on QNX 8.0, with numbers. The crash-recovery demo shows the microkernel
argument in one shot: the driver dies in the middle of a stroke and the app
keeps drawing. And the lab is a real gate: on QNX 8.0 it failed a mirrored
panel, a rate limit that dropped frames, and a crash that left fingers down,
and passed the stock driver on two guests at once.

## What we learned

How QNX's touch stack is put together below the documented surface, and how
much a fixed-priority scheduler and process isolation give a driver for free.

## What's next for Tactile

Make the lab's touch checks independent of the demo app by reading `mtouch`'s
event stream, release the fingers that were down when the driver restarts,
record sessions on a physical panel and replay them in lab fleets, run the
mmio transport on an Arm guest and on the QNX Hypervisor's virtio-input vdev,
and package the driver so it can be added to any QNX image with one line.
Other input classes (keys, rotary controllers) through virtio-input would
follow the same pattern.

## Built with

C, QNX SDP 8.0, Touch DDK, Screen, libpci, QEMU, virtio, Python, Model Context Protocol, JUnit XML

---

# The full project documentation

Everything below is the project README, with its pictures and diagrams.

## About

Tactile is a Touch DDK driver, `libmtouch-virtio.so`, that lets a QNX 8.0
guest use a virtio-input multitouch device such as QEMU's
`-device virtio-multitouch-pci`. Touches reach QNX Screen through the
standard `mtouch` service, so any Screen app gets real multi-finger input
inside a virtual machine: tap, swipe, pinch, rotate, up to ten fingers.

On top of the driver, `host/tactile_lab.py` is a touch HMI regression lab:
it boots QNX guests, replays multi-finger test cases through the driver,
checks what the app saw and what the screen shows, and writes JUnit and
Markdown reports, so a change that breaks touch fails the build
([lab](#touch-hmi-regression-lab)).

Built for the [QNX Global Hackathon](https://qnx.devpost.com/), Low-level
Software category.

**It runs on QNX 8.0.** Measured in a QEMU guest ([evidence](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/)):

| | Result on QNX 8.0 |
|---|---|
| Frames delivered | 97 of 97 in the six-gesture check; 150 of 150 in the drawing below |
| Fingers | up to 10 at once; every finger that went down was released |
| Driver latency (interrupt pulse to `mtouch` hand-off) | mean 67 µs, 99% under 256 µs |
| Same, with both CPUs busy at a lower priority | mean 74 µs, 99% under 256 µs, worst frame 1.1 ms |
| Driver crash (injected) | touch back in 7 to 12 ms after each of 10 crashes; Screen and the app kept running |

**Really built and run on QNX 8.0** — with a real licence, not a claim. Tactile was
built with `qcc` from QNX SDP 8.0 under the free non-commercial licence from
[myQNX](https://www.qnx.com/products/everywhere/) and run in a QEMU guest (serial
number and account email blurred; full-size proof in
[step 11 below](#qnx-licence)):

![myQNX licence manager: QNX SDP 8.0 developer licence, deployed — the licence Tactile was built and run under](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/qnx-licence.png)

### At a glance

| | |
|---|---|
| **Deliverable** | `libmtouch-virtio.so` — a QNX Touch DDK driver, built with QNX SDP 8.0 (`qcc`), Apache-2.0 |
| **Proves itself on** | QNX 8.0 in QEMU/KVM (see [evidence](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/)); host logic in CI on every push |
| **Transports** | virtio-pci (modern, `1af4:1052`) and virtio-mmio v2 — same `vpci_*` code path |
| **Input** | up to 10 simultaneous fingers (11 device slots), tap / swipe / pinch / rotate / circle |
| **Beyond the driver** | touch HMI regression lab (JUnit gate, parallel guests, driver faults injected) · MCP server for AI agents that saves its touches as lab cases · record → replay · supervisor + fault injection · security policy |
| **Code** | ~5,700 lines of C/Python across `src/`, `tools/`, `apps/`, `host/`, `tests/` — every non-QNX piece unit-tested with ASan/UBSan |

## Quickstart

No QNX installed yet? The host checks need only a C compiler and Python 3:

```sh
git clone https://github.com/LSUDOKO/tactile-qnx && cd tactile-qnx
make test        # parser, virtqueue (200k events), driver glue vs fake QNX, guard, gestures, MCP — all must pass
make check-qnx   # every QNX source type-checked against header stand-ins
make e2e         # optional, needs qemu-system-x86_64: QEMU's real device → our parser (PCI + MMIO passes)
```

With QNX SDP 8.0 (free non-commercial licence from [myQNX](https://www.qnx.com/products/everywhere/),
plus the *Screen Device Input Utilities* package for `mtouch`):

```sh
source ~/qnx800/qnxsdp-env.sh
make                                   # → build/x86_64/{libmtouch-virtio.so, tactile-probe, tactile-guard, tactile-verify, fingerpaint}
host/make-image.sh ~/qnx-image         # QNX image: Screen virtual display + vncserv + mtouch + Tactile at boot
host/run-qemu.sh ~/qnx-image/output    # boots with -device virtio-multitouch-pci, QMP socket, SSH :2222, VNC :5900
host/gesture.py fingers --count 10     # from a second terminal: ten real fingers in the guest
host/vncshot.py localhost:5900 screen.png
host/tactile_lab.py tests/lab/cases/*.json --image ~/qnx-image/output --guests 2   # regression lab: report in build/lab/
```

In the guest (`ssh -p 2222 root@localhost`): `fingerpaint &`, then `cat /dev/tactile/stats`.
Full walk-through with pictures: [See it work, step by step](#see-it-work-step-by-step) ·
guided tutorial: [docs/codelab.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/codelab.md).

## Demo

**▶ Watch on YouTube: https://youtu.be/oLbOIdEedxE**

[![The demo film: a gesture typed on the host draws on the QNX display beside it](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/film-teaser.gif)](https://tactile-qnx.adoranto737.workers.dev/video/tactile-demo.mp4)

**[Watch the demo film (2 min 34 s, narrated, with the author on camera and captions)](https://tactile-qnx.adoranto737.workers.dev/video/tactile-demo.mp4)**:
the problem, then the fix working: commands typed on the host on one side,
the real QNX 8.0 display drawing each gesture on the other, the path of one
touch through the stack, and the measured latency and crash recovery. The shot
list, what is recorded and what is drawn, and the photo credits are in
[docs/video-script.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/video-script.md). The music is synthesised by
[docs/film/make_audio.py](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/film/make_audio.py), so the film contains no
third-party music.

![From the film: left, a gesture is typed on the host; right, a finger draws it on the real QNX 8.0 display](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/film-split-gestures.gif)

*From the film — the whole idea in one shot. **Left:** a finger gesture is typed as a
host command (`host/gesture.py circle --steps 70`). **Right:** the same gesture, drawn
by a finger on the real QNX 8.0 Screen display in the guest. Nothing is simulated: the
touch travels QMP → QEMU's virtio device → Tactile → `mtouch` → Screen.*

![fingerpaint on QNX 8.0, drawn by scripted multi-finger gestures](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/composition.gif)

*QNX 8.0 in QEMU, recorded from the guest's display: a Screen app drawing a
circle, a three-finger swipe, a pinch, a rotation and a four-finger swipe, one
colour per finger, played at twice the speed. Every touch came through QEMU's
virtio device, the Tactile driver, `mtouch` and Screen.*

## How it works

![Tactile architecture, drawn in Excalidraw](https://tactile-qnx.adoranto737.workers.dev/docs/img/architecture-excalidraw.png)

*Drawn in Excalidraw. The editable source is
[docs/img/architecture.excalidraw](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/img/architecture.excalidraw): open it at
[excalidraw.com](https://excalidraw.com) with File, Open.*

## Architecture (Mermaid)

The Excalidraw drawing above is the hand-drawn original. Everything below is **live
Mermaid** — GitHub renders it, and anyone can copy a block into a Mermaid viewer to edit
it. There are deliberately no static architecture PNGs: the diagrams you are reading are
the source. Start with #1; each later diagram zooms into one box of the previous.

### 1 · System

*What to look for:* no simulator anywhere — the touch crosses QMP → QEMU's real
`virtio-multitouch` device → DMA virtqueue → QNX pulse → Touch DDK → Screen. The MCP
agent and `gesture.py` enter at the same QMP door a finger would.

![Diagram 1](https://tactile-qnx.adoranto737.workers.dev/docs/img/diagrams/diagram-1.png)

### 2 · Inside the driver

`libmtouch-virtio.so`, one process inside `mtouch`. File names on every box: transports
(`virtio_pci.c`/`virtio_mmio.c`) hide behind one `vpci_*` API; `virtq.c` and `vinput.c`
are portable C with no QNX headers, which is exactly why they are unit-testable on the
host. The receive thread, stats resource manager and Touch DDK glue are the QNX parts.

![Diagram 2](https://tactile-qnx.adoranto737.workers.dev/docs/img/diagrams/diagram-2.png)

### 3 · Touch sequence

*What to look for:* `t0 = ClockCycles()` at pulse receipt — latency is measured to the
return of `mtouch_driver_process_packet()`, not guessed. The failure branches (poll
fallback, move coalescing, device-reset recovery) ride the same timeline.

![Diagram 3](https://tactile-qnx.adoranto737.workers.dev/docs/img/diagrams/diagram-3.png)

### 4 · Virtio transport and virtqueue

*What to look for:* PCI and MMIO negotiate the identical state machine — the bus differs,
the protocol doesn't. One contiguous DMA allocation holds the whole ring; buffers are
device-write-only, so a full queue is flow control, never an overwrite.

![Diagram 4](https://tactile-qnx.adoranto737.workers.dev/docs/img/diagrams/diagram-4.png)

### 5 · Crash recovery

*What to look for:* process boundaries are the safety mechanism. `fault=300` crashes the
driver mid-stroke in the demo film while the app keeps drawing — that is QNX process
isolation doing work a monolithic kernel cannot.

![Diagram 5](https://tactile-qnx.adoranto737.workers.dev/docs/img/diagrams/diagram-5.png)

### 6 · Testing and proof pipeline

*What to look for:* each tier proves a different thing and no tier fakes another —
host tests prove logic, QEMU proves the device protocol, QNX 8.0 proves the claim.
CI (`.github/workflows/ci.yml`) runs the first four tiers on every push.

![Diagram 6](https://tactile-qnx.adoranto737.workers.dev/docs/img/diagrams/diagram-6.png)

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

Follow the film's layout: **host/fingers on the left, the QNX 8.0 display on the right.**
Every picture below is real output from this repository on QNX 8.0 in QEMU.
Terminal pictures are rendered from the saved command output with
[`freeze`](https://github.com/charmbracelet/freeze); animations are recordings
of the guest's display (`host/vncrec.py`) and of the host terminal
([`vhs`](https://github.com/charmbracelet/vhs)).

| **Before Tactile — the finger that does nothing** | **What you are about to watch** |
|---|---|
| ![Before Tactile: a finger touches a QNX guest display and only a mouse pointer responds — no pinch, no rotate, no second finger](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/film-problem-hand.gif) | A QNX guest in QEMU has **no driver for virtio touch**: you get one mouse pointer. No pinch. No rotate. No second finger. Steps 1–10 below are the fix, in order: build → boot → driver loads → fingers land → stats → gesture check → latency → crash recovery → AI agent → host tests. The [QNX licence](#qnx-licence) that makes the build possible closes the section. |

### 1. Build with QNX SDP 8.0

```sh
source ~/qnx800/sdp/qnxsdp-env.sh
make
```

Five `qcc` targets, no warnings: the driver, the probe tool, the supervisor,
the verifier and the demo app.

![make with qcc, then the build folder](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/01-build.png)

### 2. Make an image and boot QNX 8.0

```sh
host/make-image.sh ~/qnx-image        # QNX image with Screen, vncserv, mtouch and Tactile
host/run-qemu.sh ~/qnx-image/output   # QEMU with -device virtio-multitouch-pci
```

![QNX 8.0 booting in QEMU](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/term-boot.gif)

**The boot log as a still**


![QNX 8.0 boot log](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/02-boot.png)



### 3. The driver is loaded by QNX's touch service

`mtouch` loads `libmtouch-virtio.so`; the driver finds the device, reports
11 slots on a 32768 x 32768 surface, and is ready a few milliseconds after it
starts. Its receive thread runs at priority 21.

![processes, the driver's ready line in slog2, the mtouch threads](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/03-driver-ready.png)

### 4. Touch the screen from the host — fingers left, QNX display right

This is the film's split screen, step by step. On the **left** a finger gesture is
typed on the host; on the **right** the very same gesture lands on the real QNX 8.0
display (`fingerpaint`, a Screen app, one colour per finger):

| **Left — host: the finger gesture, typed** | **Right — QNX 8.0 guest: Screen drawing it live** |
|---|---|
| ![From the film: host/gesture.py commands typed on the left, the QNX display drawing each gesture on the right](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/film-split-gestures.gif) | ![fingerpaint on QNX 8.0 drawing a circle, swipe, pinch and rotation from the host gestures](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/composition.gif) |

```sh
host/gesture.py fingers --count 10
host/gesture.py pinch
host/gesture.py rotate
host/gesture.py swipe 0.08 0.5 --x2 0.92 --y2 0.5 --fingers 4
```

![From the film: two hands, ten coloured fingers at once on the QNX display](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/film-ten-fingers.gif)

*Ten fingers at once, each with its own colour — from the film's hand overlay; the
recording underneath is the real QNX display. The same gestures as plain guest-display
recordings (no overlay), one per pinch of the host command above:*

| Ten fingers, then a pinch | Pinch |
|---|---|
| ![ten fingers](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/ten-fingers.gif) | ![pinch](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/pinch.gif) |
| **Rotate** | **Four-finger swipe** |
| ![rotate](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/rotate.gif) | ![four-finger swipe](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/swipe-4.gif) |

### 5. Ask the driver what it saw

`/dev/tactile/stats` is a resource manager inside the driver. It counts
interrupts, events and frames and keeps a latency histogram.

![cat /dev/tactile/stats](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/04-stats.png)

### 6. Check every gesture end to end

```sh
tests/qnx/verify-gestures.sh
```

Six gestures go in from the host; the script compares what the Screen app
received with what was sent: fingers per gesture, touches against releases,
frames sent against frames delivered.

![the six-gesture check passing](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/05-verify-gestures.png)

### 7. Measure latency, idle and under load

```sh
tests/qnx/latency-report.sh
```

The driver times each frame from the interrupt pulse to the return of
`mtouch_driver_process_packet()`. The report takes the histogram once on an
idle guest and once with a busy loop on every CPU at a lower priority.

![latency idle and with every CPU busy](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/06-latency.png)

### 8. Crash the driver on purpose

```sh
start-tactile.sh fault      # in the guest: the driver raises SIGSEGV every 300 frames
```

The driver is one process on a microkernel. When it dies, `tactile-guard`
restarts `mtouch`; Screen and the app never stop. In this recording the driver
crashes twice in the middle of a stroke and drawing carries on:

![fingerpaint keeps drawing while the driver is crashed and restarted](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/crash-recovery.gif)

![the guard log: touch back within milliseconds, five times](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/07-recovery.png)

### 9. Let an AI agent use the screen

`host/tactile_mcp.py` is a Model Context Protocol server. Here a client takes
a screenshot, clears the canvas, swipes with two fingers, pinches, draws a
star with `play_script`, takes another screenshot and reads the driver's
statistics:

![an MCP client drawing on the QNX display](https://tactile-qnx.adoranto737.workers.dev/docs/img/gif/mcp-agent.gif)

![the JSON-RPC session](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/10-mcp.png)

### 10. Host tests

```sh
make test    # unit tests for everything that is not a QNX call
make e2e     # QEMU's real device against the parser, on virtio-pci and virtio-mmio
```

![make test](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/08-host-tests.png)

![make e2e](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/09-e2e.png)

### QNX licence

Built and run with QNX SDP 8.0 under the free non-commercial licence from
[myQNX](https://www.qnx.com/products/everywhere/). The serial number and
account email are blurred.

![myQNX licence manager: QNX SDP 8.0 developer licence, deployed](https://tactile-qnx.adoranto737.workers.dev/docs/img/screens/qnx-licence.png)

## Why

QNX runs touchscreens that people trust with their safety: car head units
and instrument clusters, infusion pumps and patient monitors, industrial
control panels. QNX software is in more than 275 million vehicles, by
Counterpoint Research's count ([Automotive World, 16 Dec 2025](https://www.automotiveworld.com/news/qnx-software-now-embedded-in-275-million-vehicles/)); QNX
has offered its OS for infusion pumps and patient monitoring devices since
at least 2012 ([QNX](https://www.qnx.com/news/pr_4877_1.html)), and for industrial control
([QNX industrial automation](https://qnx.software/en/industries/industrial-automation)).

Testing those touch HMIs is the bottleneck. A multi-finger gesture needs a
panel, a board and a person, or a hardware-in-the-loop bench, and benches
are few and come late. QNX's own pages say that development "has been tied
to the availability of final production hardware, creating bottlenecks and
delaying time-to-market" ([QNX virtual targets](https://qnx.software/en/software/technologies/cloud-enablement/virtual-targets)) and that teams are
"constrained by hardware availability", which is why QNX now runs in the
cloud for CI and testing ([QNX Accelerate](https://qnx.software/en/software/products-and-solutions/qnx-accelerate)). An automotive
virtualisation whitepaper calls testing "the bottleneck" in any DevOps
pipeline ([NTT Data](https://www.nttdata.com/global/en/-/media/nttdataglobal/1_files/industries/automotive/gatlecu-virtualizationwhitepaper-v03.pdf)). Yet a QNX 8.0 guest in QEMU has no touch
driver for virtio-input (we found no public one), so a VM gets a mouse
pointer and never a second finger.

Tactile closes that gap in two layers.

**The driver**, a real one, not a simulator:

- It speaks the virtio 1.2 transport directly: PCI capabilities, a split
  virtqueue in DMA memory, and an interrupt delivered as a QNX pulse.
- It plugs into QNX's own touch stack (Touch DDK, `mtouch`, Screen), so apps
  need no changes.
- It runs as a normal process on the QNX microkernel. A crash in the driver
  kills one process, which `tactile-guard` restarts while Screen and the app
  keep running. Measured on QNX 8.0: touch is back 7 to 12 ms after a crash.

**The lab**, which can make every commit a multi-finger HMI test run in a VM.
`host/tactile_lab.py` boots QNX guests, replays gesture cases through the
driver and checks what QNX did with them: every frame delivered, a touch and
a release for every finger, each touch on the right pixel, the screen against
a golden screenshot, and a latency budget. It writes JUnit and Markdown and
exits non-zero, so it can gate your CI (it needs a QNX image, so this
repository's public CI runs only its host checks). On QNX 8.0 it caught a mirrored panel, an
over-aggressive event-rate limit, and a driver crash in the middle of a
gesture that left two fingers down ([results](#touch-hmi-regression-lab)).

**Why QNX, and why it belongs in the gate.** Fixed-priority scheduling and
drivers as user-space processes are properties you can measure, and Tactile
measures them: driver latency mean 67 µs idle and 74 µs with both CPUs busy
at a lower priority (99% under 256 µs, worst frame 1.1 ms), and touch back 7
to 12 ms after each of 10 injected crashes, with Screen and the app still
running. The lab can put both in the gate: the shipped cases carry a
latency budget, and `--inject fault=N` crashes the driver mid-gesture so the
gate shows what the HMI does when touch comes back.

Beyond the driver:

- **AI agents explore the HMI and turn what they find into tests.** `host/tactile_mcp.py` is a
  Model Context Protocol server: an agent takes a screenshot of the guest,
  then taps, swipes and pinches through the real driver path, the same input
  a person would use. When it finds something, `save_test` writes the
  touches it sent as a lab case, which the lab then replays and checks on
  every commit. On QNX 8.0 a session from a scripted MCP client passed the
  lab, and failed it once the driver was misconfigured ([evidence](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/lab/mcp-to-lab/)).
- **Record on hardware, replay in VM fleets.** `tactile-verify -o` records a
  touch session from any QNX touch driver, with its timing, as a script that
  `gesture.py --play` and the lab replay into one guest or several. A gesture
  that broke the HMI on a real panel can become a regression test. (We have
  recorded in QEMU only, not yet on a physical panel.)
- **Two transports.** Besides virtio-pci (QEMU on x86) the driver speaks
  virtio-mmio, the form virtio devices take on Arm `virt` machines and in the
  QNX Hypervisor's virtio-input vdev. The mmio transport and the virtqueue
  are proven in CI against QEMU's real device, with no other driver involved.

## Touch HMI regression lab

```sh
host/tactile_lab.py tests/lab/cases/*.json --image ~/qnx-image/output --guests 2      # boot 2 guests, split the cases
host/tactile_lab.py tests/lab/cases/*.json --attach /tmp/tactile-qmp.sock,2222,5900   # or use a running guest
host/tactile_lab.py tests/lab/cases/*.json --attach ... --inject invert_x=1           # a broken driver config: must fail
host/tactile_lab.py tests/lab/cases/new.json --attach ... --update-golden            # record a new case's golden screenshot
```

A case is a gesture script (`tests/lab/cases/*.json`, the format `gesture.py`,
`tactile-verify -o` and the MCP server's `save_test` all write) with a name,
a description and an optional latency budget. For each case the lab clears
the app's canvas, plays the frames over QMP, then checks:

| Check | Fails when |
|---|---|
| clean | the canvas was not blank before the case |
| frames | the driver's `/dev/tactile/stats` counted fewer or more frames than were sent |
| touches | the app did not see one touch and one release per finger that went down |
| fingers | the most fingers down at once differs from the script |
| positions | a touch landed more than 6 px from where the script put it, scaled to the display |
| screen | more than 2% of inked 16-px cells differ from the golden screenshot (one-cell tolerance); a diff image is written |
| latency | the driver's mean latency is over the case's budget (16.7 ms, one 60 Hz frame, for the shipped cases) |

`--guests N` boots N guests from one image with QEMU `-snapshot` on free
ports and shares the cases out; `--inject OPTS` restarts the driver with
extra options for the whole run. Eight cases ship in `tests/lab/cases/`
(tap, three-finger swipe, pinch, rotate, ten fingers, circle, and the two
shipped scripts), plus one saved by an MCP session.

Run on QNX 8.0 in QEMU/KVM ([evidence](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/lab/)):

| Run | Result | Report |
|---|---|---|
| Stock driver, 2 guests booted by the lab, 9 cases shared between them | 9 of 9 pass; every frame delivered, positions within 1.3 px, every screen matches its golden | [pass-2-guests](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/pass-2-guests/report.md) |
| `invert_x=1`, a mirrored panel | 7 of 8 fail, on positions (up to 897 px off) or on the screen (26.9% to 100% of cells differ). The one pass is a vertical swipe on the centre line, which a mirror does not move | [broken-invert-x](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/broken-invert-x/report.md) |
| `rate_us=100000`, an over-aggressive move limit | 6 of 8 fail on frames sent against frames delivered; tap and ten-fingers have too few moves to be limited | [broken-rate-limit](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/broken-rate-limit/report.md) |
| `fault=40`, the driver crashes on a case's 40th frame | only the 46-frame case crashes, and it fails: the app saw 3 of 5 releases, so two fingers stayed down. `tactile-guard` had touch back after 22.3 ms and the other 8 cases pass | [fault-injection](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/fault-injection/report.md) |
| A scripted MCP client's session, saved with `save_test` | the saved 46-frame case passes, and fails with `swap_xy=1` | [mcp-to-lab](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/lab/mcp-to-lab/) |

What a failure looks like: the golden strokes in grey, the actual strokes in
colour, mismatched cells framed in red (three-finger swipe, `invert_x=1`):

![the lab's diff image for a mirrored panel](https://tactile-qnx.adoranto737.workers.dev/docs/evidence/lab/broken-invert-x/swipe-3-diagonal-diff.png)

The lab ran while the host was heavily loaded (load average 21 to 59 on 16
CPUs, recorded in each report), so its per-case mean latencies (0.1 to 2.8 ms)
and the 22.3 ms recovery are loaded-host numbers; the dedicated measurements
are in [qnx-latency.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-latency.txt) and
[qnx-recovery.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-recovery.txt).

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
| MCP server for AI agents: `screenshot`, `tap`, `long_press`, `swipe`, `pinch`, `rotate`, `play_script`, `driver_stats`, and `save_test`, which saves the agent's touches as a lab case | `host/tactile_mcp.py` |
| Touch HMI regression lab: N QNX guests, gesture cases checked for frames, touches, positions, screen against a golden and latency; JUnit and Markdown reports; driver options and faults injected | `host/tactile_lab.py`, `tests/lab/` |
| Session recording from `mtouch`'s event stream, replayed with its original timing | `tools/tactile-verify.c -o`, `gesture.py --play` |
| Latency report: idle against loaded, saved as evidence | `tests/qnx/latency-report.sh` |
| One-archive packaging (`make dist`) | `Makefile` |
| Landing page with a canvas you can draw on with several fingers, served from Cloudflare | `site/`, `wrangler.jsonc` |

Every option, the stats format, logging, tracing and the tools are described
in [docs/reference.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/reference.md). Changes are in
[CHANGELOG.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/CHANGELOG.md).

## Features in depth

### Transports — one driver, two buses (`src/virtio_pci.c`, `src/virtio_mmio.c`, `src/osdep.h`)

Both transports expose the identical `vpci_*` API (`virtio_pci.h`), so everything above
them — virtqueue, parser, Touch DDK glue, recovery — is written once. PCI discovers the
device through libpci and walks the vendor-capability list (`0x09`) to map the four virtio
windows (common, notify, ISR, device config) with `mmap_device_memory()`. MMIO maps a
fixed 0x200-byte register block and verifies the `virt` magic, device id 18 and version 2
(legacy v1 is refused with a log line that says why). The only OS-specific surface is
`osdep.h`: map/unmap device memory and allocate DMA — QNX implements it in
`osdep_qnx.c`, the e2e test guest implements it on Linux, and the transport file is
byte-identical in both. That is also why the MMIO transport could be proven against
QEMU's real device in CI before any Arm/QNX-Hypervisor run exists.

### Split virtqueue, device-writes-only (`src/virtq.c`)

virtio-input's event queue is unusual: the driver never sends data, it only posts empty
buffers for the device to fill. `virtq_init()` lays out one descriptor per buffer
(`VIRTQ_DESC_F_WRITE`), publishes all of them in the avail ring, and the receive loop is
*pop used → copy the 8-byte `virtio_input_event` out → push the buffer straight back →
notify*. Ring indices are 16-bit and wrap; `tests/test_virtq.c` drives 200,000 events
through a 64-entry queue against a simulated device to prove the wrap, and `virtq_pop()`
drops (never overruns) a used entry whose id is out of range. `SEQ_CST` fences publish
ring entries before indices, in both directions.

### Protocol B parser (`src/vinput.c`)

One `vi_parser` holds a `vi_frame` (per-slot contacts) plus the currently selected slot.
`ABS_MT_SLOT` selects (out-of-range slots set `slot = -1` and their data is counted as
`ignored`), `ABS_MT_TRACKING_ID == -1` lifts the finger (keeping its id so `mtouch` sees
the same id go up), position/pressure/major/minor/orientation update the selected contact,
and a `SYN_REPORT` returns a complete frame **only if something changed** (`dirty` gate) —
so idle polls and `BTN_TOUCH` noise never reach `mtouch`. `vi_same_contacts()` compares
slot+tracking-id sets to classify pure moves for the rate limiter, and
`vi_parser_release_all()` synthesises the all-up frame after a device reset.

### Touch DDK glue (`src/mtouch_virtio.c`)

`mtouch_driver_init()` is the whole contract: parse the `options =` string, open the
device, read its surface (`read_surface()`: name, slot count = max+1, X/Y ranges, and
which optional axes exist), announce exactly those capabilities, zero-initialise
`mtouch_driver_params_t` (see *What running on QNX taught us* — the real struct has
undocumented fields), attach with a callback table, then start the receive thread.
Per frame, `deliver()` copies the parser frame and calls
`mtouch_driver_process_packet()` **once**. Callbacks are small pure reads of that frame:
contact id = slot index (stable, unique, always `< max_touchpoints` — evdev tracking ids
are unbounded and only logged), `is_contact_down`, `get_down_count`, and `get_coords`
applying panel orientation (`swap_xy` first, then `invert_x/y`, normalised to start at 0).
Optional callbacks (`get_touch_pressure/width/height/orientation`) are registered **only**
when the device config advertises the axis; height falls back to width for round contacts.
`get_seq_id()` increments per *event* from the device handle — learned on QNX: the library
calls it with `packet == NULL`, and a per-frame id makes its queue replay the previous
finger's data. `set_event_rate()` lets `mtouch`'s own `min_event_interval` reach the
driver at run time (magic-checked device handle, atomic store).

### Real-time receive path

The thread blocks in `MsgReceivePulse()` on a private channel. Interrupts arrive as
pulses (`InterruptAttachEvent(..., _NTO_INTR_FLAGS_TRK_MSK)`): the kernel masks the line
until `InterruptUnmask()`, so an interrupt storm during drain is impossible by
construction. A `timer_create()` pulse polls every 20 ms as a safety net (and every 2 ms,
or `poll=MS`, when there is no interrupt), and every tick also checks
`DEVICE_NEEDS_RESET`. The thread runs `SCHED_FIFO` at priority 21 (`prio=`), named
`tactile-rx`; if the priority is refused (e.g. no `priority` ability under secpol) it logs
a warning and runs at `mtouch`'s priority instead of failing init — a behaviour pinned by
`tests/test_driver.c`. `ThreadCtl(_NTO_TCTL_IO)` is taken in both `init` and the thread,
because PCI config access and interrupt attach need it from the calling thread.

### Observability — stats, logging, tracing

`/dev/tactile/stats` is a real QNX resource manager (`dispatch_create()` +
`resmgr_attach()`, read/write handlers, offset-aware reads) served by its own
`tactile-stats` thread: device, slots, surface, IRQ, interrupts vs polls, events, frames,
ignored, max fingers down, rate-limit state, coalesced moves, resets, start-up time, and a
16-bucket log2 latency histogram with mean/max and p50/p99
(`stats_percentile_us()` rounds up, so p99 of 10 samples is the 10th).
`echo reset > /dev/tactile/stats` clears a measurement (root-only, `0644` attr) while
keeping device identity. Two QNX traps are handled in code: `mtouch` overrides
`iofunc_ocb_calloc()`, so the stats mount installs its own OCB allocator
(`stats_ocb_calloc/free` in `stats.c`); and logging goes through slogger2's fallback
chain in `log.c` — `mtouch`'s own buffer first (prefixed `tactile:`), else a registered
`tactile` buffer set, else stderr — so a secpol that blocks slogger2 degrades to stderr,
never to silence or a crash. `trace=1` adds one kernel USER trace event per packet
(`_NTO_TRACE_USERFIRST + 100`, frame № + latency µs) for `tracelogger`/System Profiler.

### Recovery & fault injection

Three distinct failures, three mechanisms: **(1) Device reset requested**
(`VIRTIO_STATUS_NEEDS_RESET`): lift every finger first (the device has forgotten them —
otherwise touches stick forever), then `vpci_reinit()` re-runs reset → negotiate → queue 0;
counted in `resets`; if re-init fails the driver exits `CRITICAL` and the supervisor takes
over. **(2) Interrupt silence:** the timer poll delivers anyway; `polls` in stats proves
which path carried the traffic. **(3) Driver crash:** `fault=N` raises `SIGSEGV` after N
frames; only the `mtouch` process dies, `tactile-guard -d` notices the stats path vanish
and restarts it, logging touch-back time. Measured on QNX 8.0: 6.7–12.0 ms over 10 crashes,
Screen and `fingerpaint` PIDs unchanged. `fingerpaint` itself documents the app-side trap:
Screen sends a close event for the *input device* when the driver process dies, and apps
must check the object is their own window (`apps/fingerpaint.c`).

### Host tooling, MCP/AI, and record→replay

`host/gesture.py` encodes gestures as QMP `mtt` events (one `input-send-event` call = one
frame = one `SYN_REPORT` in the guest): tap, swipe (1–10 fingers), pinch, rotate, fingers,
circle, plus JSON scripts (`--play/--save/--repeat`, timed `times` replay with >5 s pauses
capped) — the same script format `tactile-verify -o` records from *any* QNX touch driver,
so a gesture captured on a real panel becomes a VM regression test. `host/tactile_mcp.py`
is a stdio MCP server with nine validated tools (`screenshot`, `tap`, `long_press`,
`swipe`, `pinch`, `rotate`, `play_script`, `driver_stats`, `save_test`): bad coordinates return a
readable tool error and **nothing is sent to the guest**. Screenshots work against the
QNX guest's own `vncserv` (`--vnc`) or QEMU's display. `vncshot.py`/`vncrec.py` share one
dependency-free VNC client for stills and real-speed recordings. `make-image.sh` +
`run-qemu.sh` close the loop: one command to a bootable QNX image with touch at boot.

### Demo app & tools on target

`fingerpaint` (Screen) draws one colour trail per finger from the same palette the brand
uses, clears on five fingers, prints every event with `-v`, and posts once per drained
batch — measured before/after on QNX: posting per-event dropped touches under fast
multi-finger input (22/24 touches, 618/880 moves); batching restored 24/24 and 880/880
(`docs/evidence/qnx-fingerpaint-batch.txt`). `tactile-probe` talks to the raw device with
no `mtouch` involved; `tactile-verify` counts gestures from `mtouch -r` and records
sessions; `load.sh` busy-loops every CPU below driver priority for the latency-under-load
check. Full option/tool reference: [docs/reference.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/reference.md).

## Judging criteria at a glance

| Criterion | What to look at |
|---|---|
| **Technological implementation** | A complete driver on QNX 8.0 APIs: libpci, `mmap_device_memory()`, DMA memory from `mmap(MAP_PHYS\|MAP_ANON)` and `mem_offset64()`, `InterruptAttachEvent()` with pulses, `ClockCycles()`, a resource manager with read and write handlers, slogger2, kernel trace events, the Touch DDK with its optional callbacks, Screen. Two transports, virtio-pci and virtio-mmio. It builds with QNX SDP 8.0 and runs on QNX 8.0 in QEMU: 97 of 97 frames in the gesture check, about 70 µs mean latency, recovery from a crash in 7 to 12 ms. Every non-QNX piece is unit-tested on the host; in CI the parser, the virtqueue and the whole mmio transport run against QEMU's real device. See [Evidence of QNX use](#evidence-of-qnx-use) and [Testing](#testing). |
| **Design** | Drop-in: install, write one `mtouch` config line (`driver = virtio`), and every Screen app gets multitouch. Ships with a probe tool, a stats file, system logging, a supervisor, a security policy, a QEMU launcher, a gesture player with scripts, session recording and replay, an MCP server for AI agents, a demo app, a reference guide and a codelab. |
| **Potential impact** | QNX runs touch HMIs in cars (more than 275 million vehicles, [per Counterpoint](https://www.automotiveworld.com/news/qnx-software-now-embedded-in-275-million-vehicles/)), infusion pumps and patient monitors, and industrial control, and testing them waits for scarce hardware benches. Tactile and its [regression lab](#touch-hmi-regression-lab) give every commit multi-finger HMI tests in a VM: N QNX guests, JUnit out, a non-zero exit when touch breaks. On QNX 8.0 the lab passed 9 of 9 cases on two guests and failed a mirrored panel, an over-aggressive rate limit and a mid-gesture driver crash. Teams can replay touch sessions recorded on real panels and let AI testers operate the HMI. The mmio transport targets QNX guests on Arm and on the QNX Hypervisor, where the documented guest driver is Linux's. QNX's process isolation and fixed-priority scheduling are what make the driver restartable and its latency bounded under load, and both are measured: a mean latency that moves from 67 to 74 µs with every CPU busy, and touch back 7 to 12 ms after a crash. |
| **Innovation and AI** | We found no public virtio-input touch driver for QNX 8.0. An MCP server turns the driver into hands and eyes for AI agents: screenshot, then touch, through the same path as a finger, and `save_test` turns what the agent did into a replayable lab case, so exploration ends as a regression test. Latency budgets and driver fault injection are part of the gate, not a separate demo. Tactile treats the driver as an untrusted process: measured latency, a live stats endpoint, injected faults with timed recovery, self-repair after a device reset, and a policy that grants only what it uses, following the driver-isolation research below. |

### Judge's verification checklist

Every row is runnable or readable in minutes. *Pass signal* is what success looks like.

| Criterion | Do this | Pass signal |
|---|---|---|
| Technological implementation | `make test && make check-qnx` | all unit suites + type-check pass (ASan/UBSan, no warnings) |
| Technological implementation | `host/gesture.py --self-test && host/tactile_mcp.py --self-test` | QEMU accepts every gesture and every MCP tool, incl. a PNG screenshot |
| Technological implementation | `make e2e` | two passes, 6/6 gestures each, frames sent == frames parsed (PCI and MMIO) |
| Technological implementation | open [docs/evidence/qnx-mtouch.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-mtouch.txt) | driver ready line, prio-21 thread in `pidin`, 150/150 frames, app counts exact |
| Best use of QNX tech | open [qnx-latency.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-latency.txt) + [qnx-recovery.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-recovery.txt) | 67 µs idle → 74 µs loaded; 10 crashes, touch back 6.7–12.0 ms, app alive |
| Design | watch the [demo film](https://tactile-qnx.adoranto737.workers.dev/video/tactile-demo.mp4), skim [codelab](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/codelab.md) | drop-in install (`driver = virtio`), probe/stats/guard/secpol all present |
| Potential impact | read [Why](#why) + [the lab](#touch-hmi-regression-lab); `python3 host/tactile_lab.py --unit` | lab host checks pass; [pass report](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/pass-2-guests/report.md) 9/9 on two guests |
| Potential impact | with a guest up: `host/tactile_lab.py tests/lab/cases/*.json --attach SOCK,SSHPORT,VNCPORT --inject invert_x=1` | exit 1, positions and screen FAIL, diff PNGs like [this](https://tactile-qnx.adoranto737.workers.dev/docs/evidence/lab/broken-invert-x/swipe-3-diagonal-diff.png) |
| Innovation & AI | `host/tactile_mcp.py --unit`, then the MCP GIF below | agent screenshots → touches through the real driver path; bad input rejected safely |
| Innovation & AI | read [mcp-session.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/mcp-to-lab/mcp-session.txt) and [lab-replay.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/mcp-to-lab/lab-replay.txt) | `save_test` wrote the session as a case; the lab passed it, then failed it with `swap_xy=1` |
| Completeness | `ls docs/evidence/ docs/evidence/lab/` + licence screenshot above | 8 evidence logs, 5 lab runs with reports, 6 live Mermaid architectures, step-by-step screenshots/GIFs, real QNX SDP 8.0 licence |

## QNX in depth — exactly how QNX is used, and why

The table under [Evidence of QNX use](#evidence-of-qnx-use) lists the APIs; this section
explains the choices behind them — what each QNX mechanism buys, and what was rejected.

- **Touch DDK + `mtouch` service (the architecture decision).** Tactile is a *library*
  loaded by QNX's own `mtouch` (`driver = virtio` → `libmtouch-virtio.so`), not a private
  daemon speaking a custom protocol to apps. Everything downstream — scaling
  (`WxH:mode=scale`), `/dev/mtouch` event files, Screen `SCREEN_EVENT_MTOUCH_*` delivery —
  is stock QNX, so every existing Screen app gets multitouch with zero changes, and any
  future `mtouch` feature applies for free. The cost (inheriting `mtouch`'s quirks: its
  OCB allocator, its daemonising, its undocumented struct fields) is documented with fixes
  in *What running on QNX taught us*.
- **Microkernel process isolation + supervisor.** Because the driver lives in the
  `mtouch` *process*, a crash is a process exit, not a kernel panic: kernel, Screen and
  apps survive by construction. `tactile-guard` turns that property into a measured
  guarantee (restart + timed recovery), following the Nooks/driver-isolation literature.
  A monolithic driver could not offer "the app kept drawing while the driver segfaulted."
- **Pulse-based interrupts (`InterruptAttachEvent` + `MsgReceivePulse`).** QNX's idiom:
  interrupts become messages a thread can `MsgReceive` with a timeout — which is what
  makes one loop handle IRQ pulses, timer-tick polls, reset checks and shutdown pulses
  uniformly. `_NTO_INTR_FLAGS_TRK_MSK` masks the line until `InterruptUnmask()`, bounding
  interrupt storms during drain. The 20 ms safety poll covers lost interrupts; stats
  (`interrupts` vs `polls`) prove the IRQ path carries the traffic (150 vs 1 in evidence).
- **Fixed-priority scheduling (`SCHED_FIFO`, prio 21).** Touch latency budget is dominated
  by scheduling, not parsing. Priority 21 over the 98%-busy load loops at priority 10 is
  the experiment in `qnx-latency.txt`: mean moves 67.1 → 73.6 µs. The refusal fallback
  (run at `mtouch`'s priority, warn loudly) keeps the driver *usable* under a secpol that
  denies the `priority` ability instead of failing to start — tested on host.
- **Resource manager for `/dev/tactile/stats`.** A filesystem path is the most QNX-native
  observability surface there is: `cat`, `echo reset`, `ssh`, and the MCP `driver_stats`
  tool all read the same file, no socket protocol to invent or secure. The write side is
  root-only by file attribute.
- **DMA via `mmap(MAP_PHYS|MAP_ANON)` + `mem_offset64()`.** Physically contiguous,
  uncached, and — unlike a driver/ifs allocation — needs **no special kernel ability**,
  which is why the secpol grant list stays at six abilities. `mem_offset64()` yields the
  bus address handed to the device's queue registers.
- **libpci + `mmap_device_memory()`.** Device discovery, exclusive-owner attach, BAR
  reading and IRQ reporting come from QNX's PCI server; the driver only walks the virtio
  capability list from config space (`0x34` pointer, id `0x09`, 48-entry guard against a
  corrupt list) and maps each window `PROT_NOCACHE`. Bus-master + memory-decode are set,
  INTx deliberately left enabled (MSI-X vector is set to `0xffff` = none).
- **slogger2 with graceful degradation.** `log.c` chains process-default buffer →
  own `tactile` buffer set → stderr. Severities are used semantically (`CRITICAL` only
  when the driver is about to die/exit). `slog2info | grep tactile:` finds everything.
- **Kernel tracing (`trace_logi`, USER class).** `trace=1` puts each packet on the same
  timeline as the scheduler in `tracelogger`/System Profiler — (frame №, latency µs) —
  so "what ran between the interrupt and my app" is answerable. Off by default (one event
  per packet is a lot of trace bandwidth).
- **Security policy (`target/secpol-tactile.txt`).** Type `mtouch_tactile_t` grants
  exactly `io, interrupt, mem_phys, pathspace, public_channel, priority` — each annotated
  with the call that needs it, each narrowable further (`interrupt:11`, BAR ranges).
  Written, not yet applied on a booted image (honest gap, see Known limits).
- **Screen (consumer side).** `fingerpaint` uses stock `SCREEN_EVENT_MTOUCH_*` +
  `SCREEN_PROPERTY_TOUCH_ID`; its batch-post fix and close-event guard are the two
  app-writer lessons the codelab teaches. The guest image uses Screen's *virtual display*
  + QNX's own `vncserv` because SDP 8.0's free licence ships no VirtIO display driver —
  input is unaffected, display is where the workaround lives.
- **Clocks (`ClockCycles()` + `SYSPAGE_ENTRY(qtime)`) and timers (`timer_create`,
  `CLOCK_MONOTONIC`).** Cycle-counter reads time the pulse→packet path in nanoseconds
  with no syscall in the hot path; monotonic timers drive the safety poll and the
  reset-check tick immune to wall-clock steps.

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

## Threading, priority & timing model

Three threads exist because of Tactile (plus `mtouch`'s own), all named for `pidin`:

| Thread | Priority | Blocks on | Role |
|---|---|---|---|
| `tactile-rx` (receive) | 21 `SCHED_FIFO` (`prio=`, fallback: inherited) | `MsgReceivePulse()` | IRQ/timer pulses → drain → parse → `process_packet()`. The only thread on the latency path. |
| `tactile-stats` | inherited | dispatch block | Serves `/dev/tactile/stats` reads/writes. Detached; failure to register only warns. |
| `tactile-guard` (separate process) | normal | stats-path poll (1 ms, `-d` mode) | Restarts `mtouch` on death, logs recovery time to `/tmp/tactile-guard.log`. |

Timing invariants: the IRQ line stays **masked** from pulse receipt until
`InterruptUnmask()` after drain (no nested interrupt storms); `t0` is taken immediately
after `MsgReceivePulse()` returns, using `ClockCycles()` converted via
`SYSPAGE_ENTRY(qtime)->cycles_per_sec`; the rate limiter compares against the *last
delivery* cycle count with an atomic load (written by `mtouch`'s thread through
`set_event_rate()`, read by `tactile-rx` — no lock on the hot path); a queued move is
flushed on the next event or tick once the interval passes. Shutdown is a `PULSE_STOP`
pulse + `pthread_join` + `InterruptDetach` + `timer_delete` (`mtouch_driver_fini()`),
mirrored by `teardown()` on every init-failure path.

## Wire formats — what actually travels between the pieces

| Hop | Format | Defined in |
|---|---|---|
| Host → QMP | JSON-RPC `input-send-event`, `mtt` events `{type: begin/update/end/data, slot, tracking-id, axis, value}`; coordinates are fractions ×32767 | `host/gesture.py: encode()` |
| QEMU device → guest RAM | `struct virtio_input_event` (8 B: `u16 type, u16 code, u32 value`, little-endian) in WRITE-only virtqueue buffers | `src/vinput.h`, `src/virtq.h` |
| Device config | select/subsel protocol: write cfg[0..1], read size cfg[2], payload cfg[8..] (`virtio_input_absinfo` = min/max/fuzz/flat/res) | `src/vinput.c: vi_cfg_read()` |
| Driver → `mtouch` | one `mtouch_driver_process_packet(mt, &pkt, td, 0)` per changed `SYN_REPORT`; `mtouch` reads it back via the callback table | `src/mtouch_virtio.c: deliver()` |
| `mtouch` → app | `SCREEN_EVENT_MTOUCH_TOUCH/MOVE/RELEASE` with `SCREEN_PROPERTY_TOUCH_ID`, scaled per `scaling-tactile.conf` | `apps/fingerpaint.c` |
| Driver → user | text stats file (see [reference](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/reference.md)); slogger2 lines; optional USER trace events | `src/stats.c`, `src/log.c` |
| Gesture scripts | JSON `{"interval": s, "times"?: [ms…], "frames": [{"slot": [x, y]}]}` — appears=begin, stays=move, missing=end | `host/gesture.py: from_script()` |
| MCP client → server | JSON-RPC 2.0 over stdio; tools `screenshot/tap/long_press/swipe/pinch/rotate/play_script/driver_stats`, fraction coordinates, validated before anything is sent | `host/tactile_mcp.py` |

## Security model

Tactile needs six abilities under its security-policy type (`target/secpol-tactile.txt`,
type `mtouch_tactile_t`) and nothing else:

| Ability | Why | Narrow it to |
|---|---|---|
| `io` | `ThreadCtl(_NTO_TCTL_IO)` — PCI config I/O on x86 (`src/virtio_pci.c`) | — (x86 port I/O) |
| `interrupt` | `InterruptAttachEvent()` on the virtio INTx line | `interrupt:11` (your line) |
| `mem_phys` | `mmap_device_memory()` for BAR/MMIO windows | the BAR range from `tactile-probe`/`pci-tool` |
| `pathspace`, `public_channel` | `resmgr_attach()` for `/dev/tactile/stats` | — |
| `priority` | receive thread at `SCHED_FIFO` 21 | without it the driver warns and runs inherited |

Deliberately *not* needed: the DMA queue (`MAP_PHYS|MAP_ANON` requires no ability),
root-owned files (installs under `/data/tactile`, stats writes are root-only by
attribute), or network access in the guest driver (all host-side tools are separate
Python processes). Failure posture is degrade-and-log, never crash: priority refused →
inherited priority; slogger2 unreachable → stderr; stats registration fails → warning,
driver runs on; secpol blocks tracing → `trace=1` simply has no effect. Honest status:
the policy file is written and host-tested logic covers the fallbacks, but it has not
yet been applied to a booted image with `secpolcompile` (see Known limits).

## Repository layout

```
src/      the driver: transport, virtqueue, parser, Touch DDK glue, stats
tools/    tactile-probe (device check), tactile-guard (supervisor), tactile-verify (mtouch reader)
apps/     fingerpaint, a Screen app with one trail per finger
target/   files for the QNX guest: mtouch and scaling config, policy, start/load/install scripts
host/     make-image.sh and run-qemu.sh (build and boot the QNX image), gesture.py (QMP gesture
          player), tactile_mcp.py (MCP server), tactile_lab.py (touch regression lab),
          vncshot.py and vncrec.py (pictures of the display)
tests/    host unit tests, QNX header stand-ins, the QEMU end-to-end test, checks for a QNX guest,
          lab/ (regression cases and golden screenshots)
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

![A canvas drawn on QNX 8.0 through MCP tool calls](https://tactile-qnx.adoranto737.workers.dev/docs/img/qnx-mcp-agent.png)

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

Details: [docs/reference.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/reference.md).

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
| `host/tactile_mcp.py --unit`, `--self-test` | the MCP protocol, input validation, and every tool against a real QEMU, including a PNG screenshot; `save_test` names, overwrite protection, and that a saved session replays as the touches sent |
| `host/tactile_lab.py --unit` | the lab's checks: app-log and stats parsing, position matching (a mirrored panel fails), the screenshot grid compare (a 2-px shift passes, a mirrored stroke fails), PNG read and diff, JUnit and Markdown on failure, and that every shipped case loads |
| `tests/test_record.py` | `tactile-verify -o` on synthetic `mtouch` events: the recorded script replays as the same touches |
| `tests/e2e/run.py`, pass 1 | QEMU's `virtio-multitouch-pci` feeding a Linux guest that runs our `src/vinput.c`: six gestures, every frame counted and its geometry checked |
| `tests/e2e/run.py`, pass 2 | our own `src/virtio_mmio.c` and `src/virtq.c` driving QEMU's `virtio-multitouch-device` on `microvm` with no kernel driver: reset, feature negotiation, queue setup, close and re-open, then the same six gestures |

Latest end-to-end run ([full log](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/e2e-linux-guest.txt)):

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
[docs/evidence/](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/).

| Check | Result | Log |
|---|---|---|
| Build with QNX SDP 8.0 (`qcc` 12.2.0), no warnings | pass | [qnx-build.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-build.txt) |
| `tactile-probe`: PCI, DMA queue, interrupt as a pulse | 53 of 53 frames, 10 fingers | [qnx-probe.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-probe.txt) |
| Driver inside `mtouch`, receive thread at priority 21 FIFO, stats file, slogger2 | 150 of 150 frames; app saw 12 touches, 280 moves, 12 releases, as sent | [qnx-mtouch.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-mtouch.txt) |
| `tests/qnx/verify-gestures.sh` | fingers per gesture 1 3 2 2 10 1, 19 down and 19 released, 97 of 97 frames | [qnx-verify-gestures.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-verify-gestures.txt) |
| `tests/qnx/latency-report.sh` | idle: mean 67.1 µs, p99 < 256 µs. Both CPUs 98% busy: mean 73.6 µs, p99 < 256 µs, max 1138.5 µs. Numbers move between runs, because the guest shares the host with everything else: three runs on one boot gave 61 to 67 µs idle and 69 to 122 µs loaded, the highest while the host was recording video | [qnx-latency.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-latency.txt) |
| Crash recovery (`fault=300`) | 10 crashes, touch back in 6.7 to 12.0 ms; Screen and `fingerpaint` kept running | [qnx-recovery.txt](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/qnx-recovery.txt) |
| Event-rate limit (`rate_us=50000`) | 160 moves became 54; all 4 touches and 4 releases arrived | checked by hand |
| MCP server: `screenshot` (VNC), touch tools, `driver_stats` | all worked against the guest | picture above |
| Regression lab, stock driver, 2 guests | 9 of 9 cases pass | [report](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/pass-2-guests/report.md) |
| Regression lab with `invert_x=1` / `rate_us=100000` / `fault=40` | 7 of 8 / 6 of 8 / 1 of 9 cases fail, as they should | [invert_x](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/broken-invert-x/report.md) · [rate_us](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/broken-rate-limit/report.md) · [fault](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/fault-injection/report.md) |
| MCP `save_test` → lab | the saved case passes, and fails with `swap_xy=1` | [mcp-to-lab](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/lab/mcp-to-lab/) |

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

## Troubleshooting

| Symptom | Check | Fix |
|---|---|---|
| `make` fails / `qcc` not found | SDP sourced? Screen Device Input Utilities installed? | `source ~/qnx800/qnxsdp-env.sh`; install the package from QNX Software Center (see [Build](#build)) |
| `no virtio-input device #0` | QEMU started with the device? | `host/run-qemu.sh` adds `-device virtio-multitouch-pci`; or set `index=`/`mmio=` in options |
| Gestures sent, nothing draws | stats moving? `cat /dev/tactile/stats` in guest | `frames` stuck at 0 → check slog2 (`slog2info \| grep tactile:`), IRQ vs polls, and that `mtouch` loaded *our* `.so` (`LD_LIBRARY_PATH` in `start-tactile.sh`) |
| `interrupt: … polling instead` in log | INTx line taken / no IRQ from PCI server | driver polls every 2 ms and still delivers; check `polls` climbing in stats |
| Priority refused warning | secpol `priority` ability missing | either add the ability or accept inherited priority (latency degrades gracefully, driver still runs) |
| `tactile-probe` finds nothing while `mtouch` runs | device has one owner | stop the driver first: `slay tactile-guard mtouch`, probe, then `start-tactile.sh` |
| App exits when driver crashes | Screen close-event handling | check the closed object is your window before quitting (see `apps/fingerpaint.c`) |
| Stats file missing after restart | guard log | `cat /tmp/tactile-guard.log` — it records each death and touch-back time |
| No QEMU window / display | by design on the free licence | use VNC (`localhost:5900`) or `host/vncshot.py`; see *Why VNC and not the QEMU window* |
| `make e2e` exits 77 in CI | runner lacks KVM/kernel access | reported as a skip with a warning, never a silent pass; run locally for the real check |

## Known limits (honest status)

Proven on QNX 8.0: PCI transport, protocol B parsing, Touch DDK glue incl. rate limiting,
stats resmgr, slogger2, crash recovery, MCP tools, record/replay. **Not yet run on QNX**
(code written, host-tested, device-tested in the Linux e2e guest where applicable):

- virtio-mmio transport on Arm `virt` or under the QNX Hypervisor's `virtio-input` vdev
- pressure / contact-size / orientation axes (QEMU's device doesn't advertise them;
  host-pass-through devices would)
- in-place `DEVICE_NEEDS_RESET` recovery against a real resetting device
- security policy applied to a booted image; `trace=1` events read with `tracelogger`

Regression lab: the touches and positions checks read the bundled
`fingerpaint -v` log; the frames, screen and latency checks work with any
Screen app. Golden screenshots are tied to the display size (1280x768 in the
image). After a driver crash in the middle of a gesture, touch comes back but
the fingers that were down are not released (seen in the
[fault-injection run](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/evidence/lab/fault-injection/report.md)).

Known `mtouch` quirk (documented in [reference](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/reference.md)): its raw event file
repeats the second finger for 3+ finger packets — Screen apps receive every finger, and
`verify-gestures.sh` therefore checks through a Screen app. With a rate limit,
`frames + coalesced` can exceed frames sent (a held move is delivered later).

## Roadmap

1. MMIO transport on QEMU Arm `virt` (`ARCH=aarch64le`, `-device virtio-multitouch-device`)
   and under the QNX Hypervisor vdev — code and options (`mmio=ADDR,irq=N`) already exist.
2. Apply `secpol-tactile.txt` to a booted image; read `trace=1` in System Profiler on QNX.
3. virtio-keyboard companion (blocked upstream: no documented io-hid registration API for 8.0).
4. One-line image integration: a `mkqnximage` snippet any QNX image can include.
5. Regression lab: app-agnostic touch checks read from `mtouch`'s event stream instead of
   the demo app's log; release the fingers that were down when the driver restarts; run
   lab guests on Arm and under the QNX Hypervisor; other input classes (keys, rotary
   controllers) through virtio-input.

## Submission checklist (Devpost-ready)

- [x] Runs on QNX 8.0 in QEMU; numbers in [evidence](https://github.com/LSUDOKO/tactile-qnx/tree/main/docs/evidence/) (8 logs, plus 5 regression-lab runs in `docs/evidence/lab/`)
- [x] Category: **Low-level Software** — copy-ready text in [docs/devpost.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/devpost.md)
- [x] Demo film < 3 min, no third-party music: [docs/video/tactile-demo.mp4](https://tactile-qnx.adoranto737.workers.dev/video/tactile-demo.mp4) + [shot list](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/video-script.md)
- [x] Public repo, CI green (`make test`, `check-qnx`, QEMU self-tests, e2e), Apache-2.0
- [x] Landing page: https://tactile-qnx.adoranto737.workers.dev (`site/`, Cloudflare)
- [x] Codelab for the codelab prize: [docs/codelab.md](https://github.com/LSUDOKO/tactile-qnx/blob/main/docs/codelab.md)
- [ ] Upload film to YouTube, paste link + repo link into Devpost (**deadline 15 Dec 2026, 2:00 PM ET**)

## Complete repository tree

```
src/          driver: mtouch_virtio.c (Touch DDK glue, rx thread) · virtio_pci.c / virtio_mmio.c
              (transports) · virtq.c (split virtqueue) · vinput.c (protocol B parser)
              stats.c (/dev/tactile/stats resmgr) · log.c (slogger2) · osdep_qnx.c (DMA/map)
tools/        tactile-probe (raw device) · tactile-guard (supervisor) · tactile-verify (mtouch reader/recorder)
apps/         fingerpaint (Screen demo app, one trail per finger)
target/       mtouch + scaling config · secpol policy · install/start/load scripts
host/         make-image.sh · run-qemu.sh · gesture.py · tactile_mcp.py · tactile_lab.py · vncshot.py · vncrec.py · gestures/
tests/        test_vinput.c · test_virtq.c · test_driver.c · test_guard.sh · test_record.py
              e2e/ (Linux-guest PCI pass + MMIO-on-microvm pass) · qnx/ (verify-gestures, latency-report) · qnx-shim/
              lab/ (regression cases + golden screenshots)
docs/         codelab.md · reference.md · devpost.md · brand.md · video-script.md
docs/evidence/  qnx-build · qnx-probe · qnx-mtouch · qnx-verify-gestures · qnx-latency · qnx-recovery
              qnx-fingerpaint-batch · e2e-linux-guest (.txt logs)
              lab/ (regression-lab runs: reports, JUnit, screenshots, diffs, app and guard logs)
docs/img/     logo/banner (brand) · architecture.excalidraw + png · gif/ (film-split-gestures, film-ten-fingers, film-problem-hand cut from the film + guest recordings)
              screens/ (freeze terminal shots) · gif/ (guest recordings)
docs/video/   tactile-demo.mp4 (2:34 narrated film, captioned) · poster.jpg     docs/film/ soundtrack generator + VO lines
site/         landing page (Cloudflare Workers, wrangler.jsonc)      .github/workflows/ci.yml
Makefile      make / make test / make check-qnx / make e2e / make dist
README.md     this file · PLAN.md build plan · CHANGELOG.md
```

## License

Apache-2.0. See [LICENSE](https://github.com/LSUDOKO/tactile-qnx/blob/main/LICENSE). QNX and Screen are trademarks of
BlackBerry Limited; this project is not affiliated with BlackBerry.
