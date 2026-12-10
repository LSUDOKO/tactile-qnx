# Devpost submission text

Paste each section into the matching field on Devpost. Category: **Low-level Software**.

**Name:** Tactile

**Tagline:** A virtio multitouch driver for QNX 8.0: ten real fingers for a QNX guest in a virtual machine.

**Repository:** https://github.com/LSUDOKO/tactile-qnx

**Website:** https://tactile-qnx.adoranto737.workers.dev

**Video:** `docs/video/tactile-demo.mp4` in the repository (upload it to YouTube and paste the link here).

## Inspiration

QNX runs the touchscreens in cars, hospitals and factories. Teams now build
those screens in a virtual machine long before a board exists, but a QNX 8.0
guest in QEMU has no driver for virtio touch input. They test with a mouse
pointer and find gesture bugs on real hardware, late. We wanted the missing
piece to be a real driver in QNX's own touch stack, not a simulator.

## What it does

Tactile is `libmtouch-virtio.so`, a Touch DDK driver. QNX's `mtouch` service
loads it, it takes events from QEMU's `virtio-multitouch-pci` device, and every
Screen app gets multitouch: tap, swipe, pinch, rotate, up to ten fingers.

Around the driver:

- **Measured latency.** The driver times every frame with `ClockCycles()` and
  publishes a histogram at `/dev/tactile/stats`.
- **Crash recovery.** The driver is one process on a microkernel. A supervisor
  restarts it and logs how long touch was away; Screen and the app keep running.
- **Two transports.** virtio-pci, and virtio-mmio for machines without PCI.
- **AI agents can use the screen.** An MCP server gives an agent `screenshot`,
  `tap`, `swipe`, `pinch`, `rotate` and `play_script` through the real driver path.
- **Record and replay.** A touch session recorded on any QNX touch driver
  replays into a guest with its timing.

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

## Accomplishments that we're proud of

It runs on QNX 8.0, with numbers. The crash-recovery demo shows the microkernel
argument in one shot: the driver dies in the middle of a stroke and the app
keeps drawing.

## What we learned

How QNX's touch stack is put together below the documented surface, and how
much a fixed-priority scheduler and process isolation give a driver for free.

## What's next for Tactile

Run the mmio transport on an Arm guest and on the QNX Hypervisor's
virtio-input vdev, and package the driver so it can be added to any QNX image with one line.

## Built with

C, QNX SDP 8.0, Touch DDK, Screen, libpci, QEMU, virtio, Python, Model Context Protocol
