# Tactile

**A virtio multitouch driver for QNX 8.0.**

[![ci](https://github.com/LSUDOKO/tactile-qnx/actions/workflows/ci.yml/badge.svg)](https://github.com/LSUDOKO/tactile-qnx/actions/workflows/ci.yml)
[![license](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE)
![QNX 8.0](https://img.shields.io/badge/QNX-8.0-orange)
![Touch DDK](https://img.shields.io/badge/QNX-Touch%20DDK-orange)

Tactile is a Touch DDK driver, `libmtouch-virtio.so`, that lets a QNX 8.0
guest use a virtio-input multitouch device such as QEMU's
`-device virtio-multitouch-pci`. Touches reach QNX Screen through the
standard `mtouch` service, so any Screen app gets real multi-finger input
inside a virtual machine: tap, swipe, pinch, rotate, up to ten fingers.

Built for the QNX Global Hackathon, Low-level Software category.

![Tactile architecture](docs/img/architecture.png)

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
  kills one process, which `tactile-guard` restarts and times while
  Screen and the app keep running (the supervisor is checked on the host by
  `tests/test_guard.sh`).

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
| Scripted gestures over QMP: tap, swipe, pinch, rotate, ten fingers, circle; JSON gesture scripts with `--play`, `--save`, `--repeat` | `host/gesture.py`, `host/gestures/` |
| MCP server for AI agents: `screenshot`, `tap`, `long_press`, `swipe`, `pinch`, `rotate`, `play_script`, `driver_stats` | `host/tactile_mcp.py` |
| Session recording from `mtouch`'s event stream, replayed with its original timing | `tools/tactile-verify.c -o`, `gesture.py --play` |
| Latency report: idle against loaded, saved as evidence | `tests/qnx/latency-report.sh` |
| One-archive packaging (`make dist`) | `Makefile` |

Every option, the stats format, logging, tracing and the tools are described
in [docs/reference.md](docs/reference.md). Changes are in
[CHANGELOG.md](CHANGELOG.md).

## Judging criteria at a glance

| Criterion | What to look at |
|---|---|
| **Technological implementation** | A complete driver on QNX 8.0 APIs: libpci, `mmap_device_memory()`, DMA memory from `mmap(MAP_PHYS\|MAP_ANON)` and `mem_offset64()`, `InterruptAttachEvent()` with pulses, `ClockCycles()`, a resource manager with read and write handlers, slogger2, kernel trace events, the Touch DDK with its optional callbacks, Screen. Two transports, virtio-pci and virtio-mmio. Every non-QNX piece is unit-tested on the host; in CI the parser, the virtqueue and the whole mmio transport run against QEMU's real device. See [Evidence of QNX use](#evidence-of-qnx-use) and [Testing](#testing). |
| **Design** | Drop-in: install, write one `mtouch` config line (`driver = virtio`), and every Screen app gets multitouch. Ships with a probe tool, a stats file, system logging, a supervisor, a security policy, a QEMU launcher, a gesture player with scripts, session recording and replay, an MCP server for AI agents, a demo app, a reference guide and a codelab. |
| **Potential impact** | Touch HMIs are QNX's core market (automotive, medical, industrial). Tactile lets those teams build and test multitouch HMIs in QEMU and in CI, before boards exist, replay touch sessions recorded on real panels, and let AI testers operate the HMI. The mmio transport targets QNX guests on Arm and on the QNX Hypervisor, where the documented guest driver is Linux's. QNX's process isolation and fixed-priority scheduling are what make the driver restartable and its latency bounded under load. |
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
host/     run-qemu.sh (boot QNX with a touch device), gesture.py (QMP gesture player)
tests/    host unit tests, QNX header stand-ins, the QEMU end-to-end test
docs/     codelab, reference, demo script, architecture diagram, evidence logs
```

## Build

Needs QNX SDP 8.0 (free non-commercial license from myQNX) on Linux.

```sh
source ~/qnx800/qnxsdp-env.sh    # wherever your SDP is installed
make                      # x86_64; ARCH=aarch64le for Arm
ls build/x86_64/          # libmtouch-virtio.so tactile-probe tactile-guard tactile-verify fingerpaint
```

## Run in QEMU

1. Build a QNX 8.0 x86_64 QEMU image with `mkqnximage` (see
   [docs/codelab.md](docs/codelab.md)), then boot it with a touch device:

   ```sh
   host/run-qemu.sh ~/qnx-image/output
   ```

2. Copy the build and the `target/` files to the guest and install them.
   `/system` is read-only on these images, so everything goes under
   `/data/tactile`:

   ```sh
   ssh -p 2222 root@localhost mkdir -p /data/tmp-tactile
   scp -P 2222 -r build/x86_64 target/* root@localhost:/data/tmp-tactile/
   ssh -p 2222 root@localhost sh /data/tmp-tactile/install.sh /data/tmp-tactile
   ```

3. In the guest:

   ```sh
   export PATH=/data/tactile/bin:$PATH
   tactile-probe -n 5          # device found, 11 slots, 32768 x 32768
   start-tactile.sh            # mtouch with Tactile, under tactile-guard
   fingerpaint &               # draw with several fingers
   cat /dev/tactile/stats      # frames, interrupts, latency histogram
   ```

4. From the host, play gestures (or touch the QEMU window on a touchscreen):

   ```sh
   host/gesture.py pinch
   host/gesture.py fingers --count 10
   ```

Let an AI agent drive the guest: register the MCP server with your client
(for Claude Code, in `.mcp.json`), then ask it to explore the screen.

```json
{"mcpServers": {"tactile": {"command": "python3",
  "args": ["host/tactile_mcp.py", "--qmp", "/tmp/tactile-qmp.sock"]}}}
```

Record a session and replay it:

```sh
tactile-verify -o /data/session.json -s 1280x800 -t 60    # in the guest, or on a real target
host/gesture.py --play session.json                        # on the host, into any guest
```

On a machine without PCI, give the device's address instead of an index:
`options = mmio=0x1c0f0000,irq=45` (the `loc` and `intr` of a QNX Hypervisor
`vdev virtio-input`, or a slot of QEMU's Arm `virt` machine started with
`-global virtio-mmio.force-legacy=false`). This path is tested against QEMU on
x86 `microvm`, not yet on Arm or on the QNX Hypervisor.

End-to-end check on QNX: with Tactile running in the guest, `tests/qnx/verify-gestures.sh`
plays six gestures and checks the finger counts `mtouch` reported, saving the
guest output to `docs/evidence/qnx-verify-gestures.txt`.

Crash recovery: `start-tactile.sh fault` makes the driver crash every 300
frames, and `/tmp/tactile-guard.log` records each restart and its recovery
time. Real-time load: `load.sh start` runs busy loops below the driver's
priority; compare the latency histogram in `/dev/tactile/stats` before and
after.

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

**What is proven, and what is not yet:**

| Part | Status |
|---|---|
| Parser, virtqueue, virtio-mmio transport | Run against QEMU's real device in CI (the two end-to-end passes above). |
| Driver logic: packets, optional axes, rate limit, reset recovery, stats, logging | Run on the host against fakes of the QNX kernel, PCI and Touch DDK. |
| Gesture player, MCP server, session recording | Run on the host, the first two against a real QEMU. |
| Whole project against the real QNX headers and libraries | Builds with QNX SDP 8.0 (`qcc` 12.2.0, x86_64) with no warnings: [build log](docs/evidence/qnx-build.txt). |
| virtio-pci transport on QNX: libpci, BAR mapping, DMA queue, interrupt as a pulse | **Runs on QNX 8.0 in QEMU.** `tactile-probe` received 53 of 53 frames sent, up to ten fingers, in interrupt mode: [run log](docs/evidence/qnx-probe.txt). |
| The driver inside `mtouch` with Screen (Touch DDK glue, stats file, slogger2, `fingerpaint`) | Built, not yet run on QNX: it needs the `mtouch` service and the VirtIO display packages added to the image. |

Logs go to [docs/evidence/](docs/evidence/) as they are captured.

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
