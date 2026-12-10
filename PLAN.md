# Tactile build plan

Goal: a virtio multitouch driver for QNX 8.0 guests (`libmtouch-virtio.so`), built with the Touch DDK, submitted to the **Low-level Software** category of the QNX Global Hackathon.

Each step adds to a working driver. A step is done only when its check passes.

Legend: `[x]` done and checked · `[~]` code written, needs QNX SDP 8.0 to build and check · `[ ]` not started.

## Phase 0: project setup
- [x] 0.1 Repo, Apache-2.0 license, README with the judging map, this plan.
- [x] 0.2 Confirm the APIs from primary sources:
  - Touch DDK (`mtouch_driver_funcs_t`, `mtouch_driver_params_t`, `mtouch_driver_attach`, `mtouch_driver_process_packet`)
  - libpci (`pci_device_find`, `attach`, `read_ba`, `read_irq`, `cfg_rd*`)
  - secpol language
  - QEMU's `virtio-multitouch-pci` event stream and the QMP `mtt` events

## Phase 1: portable core (builds and runs on any Linux host)
- [x] 1.1 `src/vinput.c`: evdev multitouch protocol B (`ABS_MT_SLOT`, `ABS_MT_TRACKING_ID`, `ABS_MT_POSITION_X/Y`, `SYN_REPORT`) turned into a contact frame.
  - Check: `tests/test_vinput.c`, covering tap, two fingers, release, out-of-range slot, and only-changed-frames.
- [x] 1.2 `src/virtq.c`: split virtqueue for a device-writes-only queue (post buffers, pop used, recycle).
  - Check: `tests/test_virtq.c`, where a fake device pushes 200 000 events across the 16-bit index wrap.
- [x] 1.3 CI: GitHub Actions runs `make test` and the QNX syntax check on every push.
- [x] 1.4 End-to-end: `tests/e2e/run.py` boots a Linux guest with QEMU's `virtio-multitouch-pci` and checks that `src/vinput.c` parses every frame of six gestures. Runs in CI.
  - Check: 6/6 pass, log in `docs/evidence/e2e-linux-guest.txt`.

## Phase 2: virtio PCI transport on QNX (`src/virtio_pci.c`)
- [~] 2.1 Find `1af4:1052`, attach as owner, and enable memory decode and bus mastering.
- [~] 2.2 Walk the virtio vendor capabilities and map the common, notify, ISR and device config regions with `mmap_device_memory()`.
- [~] 2.3 Reset, negotiate `VIRTIO_F_VERSION_1`, set `FEATURES_OK`, set up queue 0 in DMA memory (`mmap(MAP_PHYS|MAP_ANON)`, `mem_offset64()`), set `DRIVER_OK`.
- [~] 2.4 Read the device config: name, `ABS_INFO` for the slot and the X/Y ranges.
- [~] 2.5 `tools/tactile-probe`: a standalone tool that prints the device config and live events.
  - Check: run it in the QEMU guest, touch the window, and see events.

## Phase 3: Touch DDK driver (`src/mtouch_virtio.c`)
- [~] 3.1 `mtouch_driver_init()` / `mtouch_driver_fini()`, option parsing, `mtouch_driver_attach()` with `max_touchpoints` taken from the device.
- [~] 3.2 Callbacks: `get_contact_id`, `is_contact_down`, `get_coords`, `get_down_count`.
- [~] 3.3 Receive thread at a fixed priority. On each `SYN_REPORT` that changed something, call `mtouch_driver_process_packet()` once per frame, as the docs require.
- [~] 3.4 `target/mtouch-tactile.conf`, `driver = virtio`.
- [~] 3.5 Orientation options `swap_xy`, `invert_x`, `invert_y`.
- [x] 3.6 Host test of the real driver file: `tests/test_driver.c` runs `mtouch_virtio.c` against a fake QNX kernel, PCI and Touch DDK (options, attach parameters, packets, interrupt and poll paths, stats, orientation, fault injection). It found and fixed a real bug: a refused `SCHED_FIFO` priority used to make init fail.
  - Check: `apps/fingerpaint` shows one coloured trail per finger. **This is the minimum to submit.**

## Phase 4: real-time and microkernel features
These target the "Best Use of QNX-specific Technologies" prize.
- [~] 4.1 Interrupt as a pulse: `SIGEV_PULSE_INIT` + `MsgRegisterEvent` + `InterruptAttachEvent(_NTO_INTR_FLAGS_TRK_MSK)` + `InterruptUnmask`. A 20 ms safety poll runs alongside; with no interrupt, a 2 ms poll takes over (or `poll=MS`).
- [~] 4.2 Latency: `ClockCycles()` from pulse receipt to the end of `mtouch_driver_process_packet()`, as a log2 histogram in microseconds.
- [~] 4.3 Resource manager `/dev/tactile/stats`: `cat` shows frames, events, interrupts vs polls, max contacts and the latency histogram.
- [~] 4.4 Security policy `target/secpol-tactile.txt`: the `mtouch_tactile_t` type gets only `io`, `interrupt`, `mem_phys`, `pathspace`, `public_channel` and `priority`.
- [~] 4.5 Crash isolation: the `fault=N` option makes the driver crash after N frames. `tools/tactile-guard.c` restarts mtouch and logs the recovery time. Screen and the app keep running.
  - Host check: `tests/test_guard.sh` (3 restarts of a crashing child, recovery times reported).
- [~] 4.7 `tools/tactile-verify`: reads `/dev/mtouch/touch_display0` (`mtouch -r`) and counts gestures, to check the whole QNX path without Screen.
- [~] 4.6 Load test: `target/load.sh` runs CPU hogs below the driver's priority, and the latency histogram stays flat.

## Phase 5: host tooling (testing touch UIs in a VM)
- [x] 5.1 `host/gesture.py`: scripted tap, swipe, pinch and five-finger gestures sent through QMP `input-send-event` (`mtt`).
  - Check: `host/gesture.py --self-test` starts QEMU with `virtio-multitouch-pci` and sends every gesture, and QEMU accepts them all.
- [~] 5.2 `host/run-qemu.sh`: boots a `mkqnximage` QEMU image with `virtio-vga-gl`, `virtio-multitouch-pci` and a QMP socket. Checked with `--dry-run` and the device set; not yet booted with a QNX image.

## Phase 6: submission package
- [x] 6.1 README: "Judging criteria at a glance", evidence of QNX use (files and functions), build and run steps, research papers.
- [x] 6.2 `docs/codelab.md`: "Your first QNX 8.0 touch driver with the Touch DDK on QEMU", for the codelab prize.
- [x] 6.3 `docs/video-script.md`: a 2:50 demo plan.
- [x] 6.7 Architecture diagram: `docs/img/architecture.{html,svg,png}`.
- [x] 6.4 Built with QNX SDP 8.0 and run on QNX 8.0 in QEMU; logs in `docs/evidence/` (`qnx-build`, `qnx-probe`, `qnx-mtouch`, `qnx-verify-gestures`, `qnx-latency`, `qnx-recovery`). Phases 2, 3 and 4 are verified by these runs, except the security policy (4.4), which is not applied yet.
- [ ] 6.8 Record the video.
- [x] 6.5 Public GitHub repo with topics and tags.
- [ ] 6.6 Submit on Devpost before **15 Dec 2026, 2:00 PM ET**.

## Phase 7: product hardening
`[~]` here means: logic tested on the host against the QNX header stand-ins, not yet run on QNX.
- [~] 7.1 Optional Touch DDK axes: pressure, width, height, orientation, sequence id, advertised only when the device config has the axis.
  - Check: `tests/test_driver.c` reads them back through the callbacks from a fake device with those axes.
- [~] 7.2 Event-rate limit (`rate_us=`, `set_event_rate`): moves merged, touch and release never delayed.
  - Check: 5 moves merged, newest position delivered after the interval, release immediate.
- [~] 7.3 In-place recovery from `DEVICE_NEEDS_RESET`, with a release-all frame first.
  - Check: two fingers down, device error, all-up packet, touch works again; a failed re-init aborts.
- [~] 7.4 slogger2 logging with a stderr fallback (`src/log.c`).
- [~] 7.5 Kernel trace event per packet (`trace=1`).
- [~] 7.6 Stats: p50/p99, `coalesced`, `resets`, `echo reset`.
- [x] 7.7 `gesture.py` scripts: `--play`, `--save`, `--repeat`; examples in `host/gestures/`.
  - Check: unit round trip, and QEMU accepts every script in `--self-test`.
- [x] 7.8 `make dist`, `docs/reference.md`, `CHANGELOG.md`.

## Phase 8: beyond the driver
- [x] 8.1 MCP server for AI agents (`host/tactile_mcp.py`): screenshot and touch tools over QMP.
  - Check: `--unit`, and `--self-test` drives every tool against a real QEMU, in CI.
- [x] 8.2 virtio-mmio transport, version 2 (`src/virtio_mmio.c`, `src/osdep.h`).
  - Check: `tests/e2e/mmio_init.c` runs it and `src/virtq.c` against QEMU's device on `microvm`, 6/6 gestures, in CI.
  - [ ] Not yet run on QNX, on Arm, or on the QNX Hypervisor.
- [x] 8.3 Session recording (`tactile-verify -o`) and timed replay (`gesture.py --play`).
  - Check: `tests/test_record.py`.
- [~] 8.4 `tests/qnx/latency-report.sh` (syntax-checked; needs a QNX guest).

## Phase 9: first runs on QNX 8.0 (2026-12-11)
- [x] 9.1 Build with `qcc`: two fixes (PCI command bit names, a missing include).
- [x] 9.2 `tactile-probe` on QNX: 53 of 53 frames, interrupt mode.
- [x] 9.3 Driver inside `mtouch`: four fixes found with core dumps (OCB allocator, `get_seq_id` without a packet, per-event sequence ids, zeroed params).
- [x] 9.4 Screen without a display driver: virtual display, `vncserv`, `host/vncshot.py`, `host/make-image.sh`.
- [x] 9.5 `tests/qnx/verify-gestures.sh` PASS; `tests/qnx/latency-report.sh` idle and loaded; crash recovery 7 to 12 ms; rate limit; MCP server against the guest.
- [ ] 9.6 Still to run on QNX: mmio transport, optional axes, device-reset recovery, security policy, `tracelogger`.

## Phase 10: brand, proof and the demo film (2026-12-11)
- [x] 10.1 Logo, banner, brand notes; architecture in Excalidraw.
- [x] 10.2 `host/vncrec.py`; real footage of every gesture, the crash recovery and the MCP agent.
- [x] 10.3 Terminal screenshots with `freeze`, animations, README walk-through, licence screenshot.
- [x] 10.4 `fingerpaint` no longer loses events under fast multi-finger input (measured before and after).
- [x] 10.5 The demo film, 95 s, with a synthesised soundtrack (`docs/video/tactile-demo.mp4`).
- [ ] 10.6 Upload the film to YouTube and submit on Devpost (text in `docs/devpost.md`).

## Stretch
- [ ] Keyboard through `virtio-keyboard-pci`. Needs an io-hid registration API, which isn't documented for 8.0.
- [ ] Run the mmio transport in a QNX Hypervisor guest against the hypervisor's virtio-input vdev (code done in 8.2).
- [ ] aarch64 build on the QEMU `virt` machine with the mmio transport (code done in 8.2).
