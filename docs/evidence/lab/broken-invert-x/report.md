# Tactile lab: driver mis-configured with invert_x=1 (must fail)

- 1 QNX 8.0 guest(s) in QEMU, booted and ready in 2 s
- driver options injected: `invert_x=1`
- checked 2026-12-15 11:41 UTC; host load average 21.6 on 16 CPUs (latency rises when the host starves the guest)

**FAIL**: 1 of 8 cases passed in 84 s.

| Case | Guest | Frames sent / delivered | Touches / releases (expected) | Fingers | Worst position error | Screen vs golden | Mean latency | Result |
|---|---|---|---|---|---|---|---|---|
| circle-left | guest0 | 22 / 22 | 1 / 1 (1) | 1 (1) | 1.0 px | 93.2% cells differ | 256.7 µs | **FAIL** |
| pinch-off-centre | guest0 | 22 / 22 | 2 / 2 (2) | 2 (2) | 384.0 px | 70.8% cells differ | 276.9 µs | **FAIL** |
| rotate-120 | guest0 | 22 / 22 | 2 / 2 (2) | 2 (2) | 897.0 px | 92.6% cells differ | 269.8 µs | **FAIL** |
| swipe-3-diagonal | guest0 | 22 / 22 | 3 / 3 (3) | 3 (3) | 896.0 px | 85.1% cells differ | 373.7 µs | **FAIL** |
| swipe-up-home | guest0 | 9 / 9 | 1 / 1 (1) | 1 (1) | 1.2 px | 0.0% cells differ | 428.8 µs | pass |
| tap | guest0 | 2 / 2 | 1 / 1 (1) | 1 (1) | 716.4 px | 100.0% cells differ | 428.5 µs | **FAIL** |
| ten-fingers | guest0 | 7 / 7 | 10 / 10 (10) | 10 (10) | 32.8 px | 29.0% cells differ | 2333.4 µs | **FAIL** |
| zoom-then-pan | guest0 | 11 / 11 | 2 / 2 (2) | 2 (2) | 1.0 px | 26.9% cells differ | 714.4 µs | **FAIL** |

## circle-left: failed

- screen: 276 of 296 ink cells differ from the golden (93.2%, limit 2%)

## pinch-off-centre: failed

- positions: 2 of 2 touches more than 6 px off; worst 384.0 px
- screen: 68 of 96 ink cells differ from the golden (70.8%, limit 2%)

## rotate-120: failed

- positions: 2 of 2 touches more than 6 px off; worst 897.0 px
- screen: 214 of 231 ink cells differ from the golden (92.6%, limit 2%)

## swipe-3-diagonal: failed

- positions: 3 of 3 touches more than 6 px off; worst 896.0 px
- screen: 527 of 619 ink cells differ from the golden (85.1%, limit 2%)

## tap: failed

- positions: 1 of 1 touches more than 6 px off; worst 716.4 px
- screen: 2 of 2 ink cells differ from the golden (100.0%, limit 2%)

## ten-fingers: failed

- positions: 10 of 10 touches more than 6 px off; worst 32.8 px
- screen: 18 of 62 ink cells differ from the golden (29.0%, limit 2%)

## zoom-then-pan: failed

- screen: 36 of 134 ink cells differ from the golden (26.9%, limit 2%)
