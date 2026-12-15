# Tactile lab: stock driver, 2 QNX 8.0 guests in parallel

- 2 QNX 8.0 guest(s) in QEMU, booted and ready in 40 s
- driver: stock configuration
- checked 2026-12-15 11:52 UTC; host load average 34.3 on 16 CPUs (latency rises when the host starves the guest)

**PASS**: 9 of 9 cases passed in 118 s.

| Case | Guest | Frames sent / delivered | Touches / releases (expected) | Fingers | Worst position error | Screen vs golden | Mean latency | Result |
|---|---|---|---|---|---|---|---|---|
| agent-tap-swipe-spread | guest0 | 46 / 46 | 5 / 5 (5) | 2 (2) | 1.3 px | 0.0% cells differ | 796.2 µs | pass |
| circle-left | guest1 | 22 / 22 | 1 / 1 (1) | 1 (1) | 0.0 px | 0.0% cells differ | 348.2 µs | pass |
| pinch-off-centre | guest0 | 22 / 22 | 2 / 2 (2) | 2 (2) | 1.3 px | 0.0% cells differ | 1579.4 µs | pass |
| rotate-120 | guest1 | 22 / 22 | 2 / 2 (2) | 2 (2) | 1.0 px | 0.0% cells differ | 948.9 µs | pass |
| swipe-3-diagonal | guest0 | 22 / 22 | 3 / 3 (3) | 3 (3) | 1.2 px | 0.0% cells differ | 1672.4 µs | pass |
| swipe-up-home | guest1 | 9 / 9 | 1 / 1 (1) | 1 (1) | 0.6 px | 0.0% cells differ | 697.5 µs | pass |
| tap | guest0 | 2 / 2 | 1 / 1 (1) | 1 (1) | 0.7 px | 0.0% cells differ | 369.0 µs | pass |
| ten-fingers | guest1 | 7 / 7 | 10 / 10 (10) | 10 (10) | 1.2 px | 0.0% cells differ | 1188.4 µs | pass |
| zoom-then-pan | guest0 | 11 / 11 | 2 / 2 (2) | 2 (2) | 1.0 px | 0.0% cells differ | 1198.2 µs | pass |
