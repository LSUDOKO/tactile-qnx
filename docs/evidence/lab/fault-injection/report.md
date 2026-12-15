# Tactile lab: driver crashes on its 40th frame of a case (fault=40), restarted by tactile-guard

- 1 QNX 8.0 guest(s) in QEMU, booted and ready in 19 s
- driver options injected: `fault=40`
- checked 2026-12-15 12:02 UTC; host load average 24.1 on 16 CPUs (latency rises when the host starves the guest)

**FAIL**: 8 of 9 cases passed in 77 s.

| Case | Guest | Frames sent / delivered | Touches / releases (expected) | Fingers | Worst position error | Screen vs golden | Mean latency | Result |
|---|---|---|---|---|---|---|---|---|
| agent-tap-swipe-spread | guest0 | 46 / 0 | 5 / 3 (5) | 2 (2) | 1.3 px | 3.3% cells differ | 0.0 µs | **FAIL** |
| circle-left | guest0 | 22 / 22 | 1 / 1 (1) | 1 (1) | 0.0 px | 0.0% cells differ | 193.2 µs | pass |
| pinch-off-centre | guest0 | 22 / 22 | 2 / 2 (2) | 2 (2) | 1.3 px | 0.0% cells differ | 435.8 µs | pass |
| rotate-120 | guest0 | 22 / 22 | 2 / 2 (2) | 2 (2) | 1.0 px | 0.0% cells differ | 981.9 µs | pass |
| swipe-3-diagonal | guest0 | 22 / 22 | 3 / 3 (3) | 3 (3) | 1.2 px | 0.0% cells differ | 644.1 µs | pass |
| swipe-up-home | guest0 | 9 / 9 | 1 / 1 (1) | 1 (1) | 0.6 px | 0.0% cells differ | 145.0 µs | pass |
| tap | guest0 | 2 / 2 | 1 / 1 (1) | 1 (1) | 0.7 px | 0.0% cells differ | 116.0 µs | pass |
| ten-fingers | guest0 | 7 / 7 | 10 / 10 (10) | 10 (10) | 1.2 px | 0.0% cells differ | 2170.9 µs | pass |
| zoom-then-pan | guest0 | 11 / 11 | 2 / 2 (2) | 2 (2) | 1.0 px | 0.0% cells differ | 911.2 µs | pass |

## agent-tap-swipe-spread: failed

- frames: sent 46, driver delivered 0
- touches: expected 5 touches and releases, app saw 5 and 3
- screen: 6 of 183 ink cells differ from the golden (3.3%, limit 2%)
