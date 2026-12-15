# Tactile touch HMI lab

- 1 QNX 8.0 guest(s) in QEMU, booted and ready in 7 s
- driver: stock configuration
- checked 2026-12-15 11:48 UTC; host load average 59.1 on 16 CPUs (latency rises when the host starves the guest)

**PASS**: 1 of 1 cases passed in 28 s.

| Case | Guest | Frames sent / delivered | Touches / releases (expected) | Fingers | Worst position error | Screen vs golden | Mean latency | Result |
|---|---|---|---|---|---|---|---|---|
| agent-tap-swipe-spread | guest0 | 46 / 46 | 5 / 5 (5) | 2 (2) | 1.3 px | 0.0% cells differ | 757.1 µs | pass |
