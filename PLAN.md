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
  - Check: `apps/fingerpaint` shows one coloured trail per finger. **This is the minimum to submit.**

## Phase 4: real-time and microkernel features
These target the "Best Use of QNX-specific Technologies" prize.
- [~] 4.1 Interrupt as a pulse: `SIGEV_PULSE_INIT` + `MsgRegisterEvent` + `InterruptAttachEvent(_NTO_INTR_FLAGS_TRK_MSK)` + `InterruptUnmask`. Falls back to a 1 ms timer pulse if no IRQ fires (known issue: IRQ 10 is dead on the QEMU image).
- [~] 4.2 Latency: `ClockCycles()` from pulse receipt to the end of `mtouch_driver_process_packet()`, as a log2 histogram in microseconds.
- [~] 4.3 Resource manager `/dev/tactile/stats`: `cat` shows frames, events, interrupts vs polls, max contacts and the latency histogram.
- [~] 4.4 Security policy `target/secpol-tactile.txt`: the `mtouch_tactile_t` type gets only `io`, `interrupt`, `mem_phys` and its own path.
- [~] 4.5 Crash isolation: the `fault=N` option makes the driver crash after N frames. `target/tactile-guard.sh` restarts mtouch and logs the recovery time. Screen and the app keep running.
- [~] 4.6 Load test: `target/load.sh` runs CPU hogs below the driver's priority, and the latency histogram stays flat.

## Phase 5: host tooling (testing touch UIs in a VM)
- [x] 5.1 `host/gesture.py`: scripted tap, swipe, pinch and five-finger gestures sent through QMP `input-send-event` (`mtt`).
  - Check: `host/gesture.py --self-test` starts QEMU with `virtio-multitouch-pci` and sends every gesture, and QEMU accepts them all.
- [x] 5.2 `host/run-qemu.sh`: boots the QNX QSTI image with `virtio-vga-gl`, `virtio-multitouch-pci` and a QMP socket.

## Phase 6: submission package
- [x] 6.1 README: "Judging criteria at a glance", evidence of QNX use (files and functions), build and run steps, research papers.
- [x] 6.2 `docs/codelab.md`: "Your first QNX 8.0 touch driver with the Touch DDK on QEMU", for the codelab prize.
- [x] 6.3 `docs/video-script.md`: a 2:50 demo plan.
- [ ] 6.4 Build on QNX SDP 8.0, run every `[~]` check, save logs to `docs/evidence/`, record the video.
- [ ] 6.5 Make the GitHub repo public, add topics, submit on Devpost before **15 Dec 2026, 2:00 PM ET**.

## Stretch
- [ ] Keyboard through `virtio-keyboard-pci`. Needs an io-hid registration API, which isn't documented for 8.0.
- [ ] A QNX Hypervisor guest using the hypervisor's virtio-input vdev.
- [ ] aarch64 build for the Raspberry Pi 5 / `qemu-virt` target.
