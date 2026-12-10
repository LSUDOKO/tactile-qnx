# Changelog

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
