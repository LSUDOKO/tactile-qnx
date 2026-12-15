# Tactile lab: driver mis-configured with rate_us=100000 (must fail)

- 1 QNX 8.0 guest(s) in QEMU, booted and ready in 5 s
- driver options injected: `rate_us=100000`
- checked 2026-12-15 11:46 UTC; host load average 55.5 on 16 CPUs (latency rises when the host starves the guest)

**FAIL**: 2 of 8 cases passed in 122 s.

| Case | Guest | Frames sent / delivered | Touches / releases (expected) | Fingers | Worst position error | Screen vs golden | Mean latency | Result |
|---|---|---|---|---|---|---|---|---|
| circle-left | guest0 | 22 / 11 | 1 / 1 (1) | 1 (1) | 0.0 px | 0.0% cells differ | 362.2 µs | **FAIL** |
| pinch-off-centre | guest0 | 22 / 15 | 2 / 2 (2) | 2 (2) | 1.3 px | 0.0% cells differ | 583.3 µs | **FAIL** |
| rotate-120 | guest0 | 22 / 12 | 2 / 2 (2) | 2 (2) | 1.0 px | 0.0% cells differ | 435.9 µs | **FAIL** |
| swipe-3-diagonal | guest0 | 22 / 16 | 3 / 3 (3) | 3 (3) | 1.2 px | 0.0% cells differ | 428.0 µs | **FAIL** |
| swipe-up-home | guest0 | 9 / 5 | 1 / 1 (1) | 1 (1) | 0.6 px | 0.0% cells differ | 362.7 µs | **FAIL** |
| tap | guest0 | 2 / 2 | 1 / 1 (1) | 1 (1) | 0.7 px | 0.0% cells differ | 154.2 µs | pass |
| ten-fingers | guest0 | 7 / 7 | 10 / 10 (10) | 10 (10) | 1.2 px | 0.0% cells differ | 2789.1 µs | pass |
| zoom-then-pan | guest0 | 11 / 6 | 2 / 2 (2) | 2 (2) | 1.0 px | 9.4% cells differ | 1858.7 µs | **FAIL** |

## circle-left: failed

- frames: sent 22, driver delivered 11

## pinch-off-centre: failed

- frames: sent 22, driver delivered 15

## rotate-120: failed

- frames: sent 22, driver delivered 12

## swipe-3-diagonal: failed

- frames: sent 22, driver delivered 16

## swipe-up-home: failed

- frames: sent 9, driver delivered 5

## zoom-then-pan: failed

- frames: sent 11, driver delivered 6
- screen: 10 of 106 ink cells differ from the golden (9.4%, limit 2%)
