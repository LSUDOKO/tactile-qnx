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

Below is the project README, with its pictures and diagrams; a few long reference sections are linked at the end.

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

## License

Apache-2.0. See [LICENSE](https://github.com/LSUDOKO/tactile-qnx/blob/main/LICENSE). QNX and Screen are trademarks of
BlackBerry Limited; this project is not affiliated with BlackBerry.

## More in the README

These sections are on GitHub, left out here for length:

- [Features in depth](https://github.com/LSUDOKO/tactile-qnx#features-in-depth)
- [Judging criteria at a glance](https://github.com/LSUDOKO/tactile-qnx#judging-criteria-at-a-glance)
- [Threading, priority & timing model](https://github.com/LSUDOKO/tactile-qnx#threading-priority--timing-model)
- [Wire formats — what actually travels between the pieces](https://github.com/LSUDOKO/tactile-qnx#wire-formats--what-actually-travels-between-the-pieces)
- [Security model](https://github.com/LSUDOKO/tactile-qnx#security-model)
- [Repository layout](https://github.com/LSUDOKO/tactile-qnx#repository-layout)
- [Build](https://github.com/LSUDOKO/tactile-qnx#build)
- [Run in QEMU](https://github.com/LSUDOKO/tactile-qnx#run-in-qemu)
- [Testing](https://github.com/LSUDOKO/tactile-qnx#testing)
- [Research behind the design](https://github.com/LSUDOKO/tactile-qnx#research-behind-the-design)
- [Troubleshooting](https://github.com/LSUDOKO/tactile-qnx#troubleshooting)
- [Submission checklist (Devpost-ready)](https://github.com/LSUDOKO/tactile-qnx#submission-checklist-devpost-ready)
- [Complete repository tree](https://github.com/LSUDOKO/tactile-qnx#complete-repository-tree)
