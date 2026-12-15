# Devpost submission text

Paste each section into the matching field on Devpost. Category: **Low-level Software**.

**Name:** Tactile

**Tagline:** A virtio multitouch driver for QNX 8.0, and a regression lab that turns QNX VMs into a CI gate for touch HMIs.

**Repository:** https://github.com/LSUDOKO/tactile-qnx

**Website:** https://tactile-qnx.adoranto737.workers.dev

**Video:** `docs/video/tactile-demo.mp4` in the repository (upload it to YouTube and paste the link here).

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
