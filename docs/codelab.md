# Codelab: write, run and test a QNX 8.0 touch driver, in a VM

![Tactile: a virtio multitouch driver for QNX 8.0](img/banner.png)

In this codelab you build **Tactile**, a real multitouch driver for QNX 8.0
written with the Touch DDK. You boot QNX 8.0 in QEMU with a virtual touchscreen,
load the driver into QNX's own `mtouch` service and draw with ten fingers. Then
you open the driver up: how it finds a PCI device, receives events through a
virtqueue, turns them into touch frames and survives its own crash. Finally you
turn the VM into a CI gate that fails the build when touch breaks.

Every screenshot, GIF and log in this codelab was recorded on **QNX 8.0.0** in
QEMU/KVM from this repository. The raw logs are in [docs/evidence/](evidence/).

| | |
|---|---|
| **Time** | about 90 minutes (steps 1–5 take about 30) |
| **Level** | you know C; no driver or QNX experience needed |
| **You end with** | a working QNX 8.0 touch driver, a measured latency histogram, a crash you survived, and a touch regression test |
| **Video of the result** | https://youtu.be/oLbOIdEedxE |

[![The demo film: a gesture typed on the host draws on the QNX display](img/gif/film-teaser.gif)](https://youtu.be/oLbOIdEedxE)

## Contents

0. [What you will learn](#0-what-you-will-learn)
1. [The big picture](#1-the-big-picture)
2. [What you need](#2-what-you-need)
3. [Check the parts that need no QNX](#3-check-the-parts-that-need-no-qnx)
4. [Build the driver with QNX SDP 8.0](#4-build-the-driver-with-qnx-sdp-80)
5. [Make a QNX image and boot it](#5-make-a-qnx-image-and-boot-it-with-a-touch-device)
6. [Look at what is running](#6-look-at-what-is-running)
7. [Draw with ten fingers](#7-draw-with-ten-fingers)
8. [Inside the driver](#8-inside-the-driver)
9. [Measure it](#9-measure-it)
10. [Crash it](#10-crash-it)
11. [Lock it down](#11-lock-it-down)
12. [Hand the screen to an AI agent](#12-hand-the-screen-to-an-ai-agent)
13. [Record once, replay forever](#13-record-once-replay-forever)
14. [Gate a touch UI in CI](#14-gate-a-touch-ui-in-ci)
15. [Troubleshooting](#15-troubleshooting)
16. [Where to go next](#16-where-to-go-next)

---

## 0. What you will learn

By the end you will have used, in working code, these QNX 8.0 pieces:

| QNX 8.0 piece | What you do with it | Step |
|---|---|---|
| QNX SDP 8.0, `qcc` | cross-compile a driver, tools and a Screen app | 4 |
| `mkqnximage` | build a bootable QNX 8.0 image with touch support | 5 |
| Touch DDK + `mtouch` | write a driver library that QNX's touch service loads | 8 |
| libpci, `mmap_device_memory()` | find a PCI device and map its registers | 8 |
| `mmap(MAP_PHYS)`, `mem_offset64()` | allocate DMA memory for a virtqueue | 8 |
| `InterruptAttachEvent()`, pulses | take an interrupt as a message on a real-time thread | 8 |
| Resource manager | publish live driver stats at `/dev/tactile/stats` | 9 |
| `ClockCycles()`, `on -p` | measure latency under load on a priority scheduler | 9 |
| Process isolation | crash the driver and keep the app running | 10 |
| Security policy (`secpol`) | give the driver only the abilities it uses | 11 |
| Screen | receive `SCREEN_EVENT_MTOUCH_*` events in an app | 7 |
| slogger2 | log from a driver and read it with `slog2info` | 6 |

And three ideas you can reuse in your own QNX projects: **test everything that
is not a QNX call on the host**, **measure instead of guess**, and **make a
crash a recoverable event, not a disaster**.

---

## 1. The big picture

A QNX 8.0 guest in QEMU has no driver for virtio touch input, so a VM gets one
mouse pointer and never a second finger:

![Before Tactile: a finger on the QNX guest gets only a mouse pointer](img/gif/film-problem-hand.gif)

Tactile fills that gap. One touch travels like this:

![Tactile architecture, drawn in Excalidraw](img/architecture-excalidraw.png)

1. **Host.** `host/gesture.py` (or an AI agent through the MCP server) sends
   multitouch frames to QEMU over its QMP socket.
2. **QEMU.** `virtio-multitouch-pci` turns each frame into evdev events and
   puts them in a virtqueue in the guest's memory, then raises an interrupt.
3. **Transport.** Tactile found the device with libpci and built the virtqueue
   in DMA memory. The interrupt arrives as a QNX pulse.
4. **Driver.** A priority-21 thread drains the queue, parses the events into
   touch slots and hands each frame to `mtouch_driver_process_packet()`.
5. **QNX touch stack.** `mtouch` scales the coordinates and passes the touches
   to Screen, which sends `SCREEN_EVENT_MTOUCH_*` to the app.
6. **Display.** Screen draws on its virtual display; QNX's `vncserv` serves it
   to the host.

The same path as a system diagram:

![System diagram](img/diagrams/diagram-1.png)

And inside the driver, with the file that implements each box:

![Inside the driver](img/diagrams/diagram-2.png)

Keep this picture open; every step below lights up one box of it.

---

## 2. What you need

- A Linux PC (x86_64), with KVM if possible.
- **QNX SDP 8.0** with a free non-commercial licence from
  [myQNX](https://www.qnx.com/products/everywhere/). Install it with QNX
  Software Center. On Arch or other non-Ubuntu hosts, an Ubuntu 24.04
  container (distrobox) works well; that is how this codelab was recorded.
- The **Screen Device Input Utilities** package (it provides `mtouch`; see step 5).
- **QEMU 8.1 or newer**, which has the `virtio-multitouch-pci` device. The
  evidence here used QEMU 11.1.3.
- Python 3 on the host. No pip packages are needed.
- A VNC viewer (optional; `host/vncshot.py` takes pictures without one).
- This repository:

```sh
git clone https://github.com/LSUDOKO/tactile-qnx
cd tactile-qnx
```

This is the licence the evidence was built and run under (serial and email
blurred):

![myQNX licence manager: QNX SDP 8.0 developer licence](img/screens/qnx-licence.png)

---

## 3. Check the parts that need no QNX

Everything that is not a QNX call is tested on the host, with ASan and UBSan.
Run it first so you know the tree is good. **You need no QNX licence for this
step.**

```sh
make test        # parser, virtqueue, driver glue vs a fake QNX, supervisor, gestures, MCP
make check-qnx   # type-check every QNX source against header stand-ins
make e2e         # QEMU's real touch device feeding our parser in a tiny Linux guest
```

![make test](img/screens/08-host-tests.png)

The last one is worth a look. `tests/e2e/run.py` boots a Linux kernel in QEMU
with `-device virtio-multitouch-pci`, plays six gestures through QMP and checks
that our parser (`src/vinput.c`, the same file the QNX driver uses) sees every
frame, over both the PCI and the MMIO transport:

![make e2e](img/screens/09-e2e.png)

```
e2e: guest name='QEMU Virtio MultiTouch' slots=11 (accel=kvm)
  PASS  pinch           sent  22 frames, guest parsed  22, max fingers 2
  PASS  ten-fingers     sent   7 frames, guest parsed   7, max fingers 10
```

**Why this matters.** Driver bugs are expensive to find on the target. By
keeping `virtq.c` and `vinput.c` free of QNX headers, they run on the host in
milliseconds, under sanitizers, in CI on every push. The QNX-specific code is a
thin layer on top.

> **Checkpoint:** `make test` ends with every suite passing and exit status 0.

---

## 4. Build the driver with QNX SDP 8.0

```sh
source ~/qnx800/qnxsdp-env.sh
make
ls build/x86_64
# libmtouch-virtio.so  tactile-probe  tactile-guard  tactile-verify  fingerpaint
```

![make with qcc, then the build folder](img/screens/01-build.png)

![The build, recorded](img/gif/term-build.gif)

Five `qcc` targets, zero warnings:

| Output | What it is |
|---|---|
| `libmtouch-virtio.so` | the Touch DDK driver that `mtouch` loads |
| `tactile-guard` | a supervisor that restarts `mtouch` if the driver dies |
| `tactile-probe` | reads the raw device without `mtouch` |
| `tactile-verify` | reads `mtouch`'s event stream; records sessions |
| `fingerpaint` | a Screen app that draws one colour per finger |

The driver line from [qnx-build.txt](evidence/qnx-build.txt):

```
qcc -Vgcc_ntox86_64 -O2 -g -Wall -Wextra -std=gnu11 -shared -fPIC \
    -o build/x86_64/libmtouch-virtio.so src/mtouch_virtio.c src/stats.c src/virtio_pci.c \
    src/virtio_mmio.c src/osdep_qnx.c src/log.c src/vinput.c src/virtq.c \
    -lpci -linputevents -lslog2
```

`mtouch` loads drivers by name: `driver = virtio` in its config means
`libmtouch-virtio.so`. That is the whole naming contract.

> **Checkpoint:** `build/x86_64/` holds the five files above.

---

## 5. Make a QNX image and boot it with a touch device

The base SDP install lacks the touch service. In the QNX Software Center,
open the **Available** tab, search for `Device Input`, and install
**QNX SDP 8.0 Screen Device Input Utilities**. Then:

```sh
host/make-image.sh ~/qnx-image          # in the shell where qnxsdp-env.sh is sourced
host/run-qemu.sh ~/qnx-image/output     # on the host, where QEMU is installed
```

![QNX 8.0 booting in QEMU](img/gif/term-boot.gif)

`make-image.sh` runs `mkqnximage` and adds, through its `local/snippets`
files, everything touch needs: Screen, QNX's VNC server, `mtouch` and the
Tactile build, all started at boot. `run-qemu.sh` boots the image with
`-device virtio-multitouch-pci`, a QMP socket for scripted gestures, and port
forwards for ssh (2222) and VNC (5900). Run it with `--dry-run` to see the
QEMU command line.

![QNX 8.0 boot log](img/screens/02-boot.png)

There is no QEMU window. QNX SDP 8.0 has no VirtIO display driver in the free
licence's packages, so Screen runs on its **virtual display** with the
software renderer, and QNX's own VNC server shows it. Open it with any VNC
viewer at `localhost:5900`, or take a picture:

```sh
host/vncshot.py localhost:5900 screen.png
```

> **Checkpoint:** `ssh -p 2222 root@localhost uname -a` prints
> `QNX ... 8.0.0 ... x86pc x86_64`.

---

## 6. Look at what is running

```sh
ssh -p 2222 root@localhost
pidin ar | grep -E "screen|vncserv|mtouch|tactile"
slog2info | grep -i tactile
```

![processes, the driver's ready line in slog2, the mtouch threads](img/screens/03-driver-ready.png)

You should see Screen, `vncserv`, `tactile-guard` and `mtouch`. The driver's
start line in the system log:

```
tactile.307224  driver  'QEMU Virtio MultiTouch' ready: 11 slots, 32768x32768, irq 11, started in 2506 us
```

QEMU reports a slot range of 0 to 10, which means **11** slots: the maximum
is an index, not a count.

To look at the raw device without `mtouch`, stop the driver first (the device
has one owner) and run the probe:

```sh
slay tactile-guard mtouch
tactile-probe -n 5              # then play a gesture from the host
start-tactile.sh                # bring touch back
```

Real output from [qnx-probe.txt](evidence/qnx-probe.txt), for one tap in the
middle of the screen:

```
# pci-tool -v | grep 1af4
	vid/did: 1af4/1052                  <- virtio-input, modern
# tactile-probe -n 3
device  QEMU Virtio MultiTouch
irq     11
  ABS_MT_SLOT          min 0 max 10
  ABS_MT_POSITION_X    min 0 max 32767
queue   64 buffers
mode    interrupt pulse
  ABS_MT_SLOT        0
  ABS_MT_TRACKING_ID 0
  ABS_MT_POSITION_X  16384
  ABS_MT_POSITION_Y  16384
  SYN_REPORT         0
```

> **Checkpoint:** `slog2info` shows the `ready:` line with `11 slots`.

---

## 7. Draw with ten fingers

In the guest:

```sh
fingerpaint &
```

On the host:

```sh
host/gesture.py pinch
host/gesture.py fingers --count 10
host/gesture.py rotate
host/gesture.py swipe 0.08 0.5 --x2 0.92 --y2 0.5 --fingers 4
host/gesture.py circle
host/vncshot.py localhost:5900 screen.png
```

Host on the left, the real QNX 8.0 display on the right:

![Gestures typed on the host draw on the QNX display](img/gif/film-split-gestures.gif)

| Ten fingers | Pinch |
|---|---|
| ![ten fingers](img/gif/ten-fingers.gif) | ![pinch](img/gif/pinch.gif) |
| **Rotate** | **Four-finger swipe** |
| ![rotate](img/gif/rotate.gif) | ![four-finger swipe](img/gif/swipe-4.gif) |

Each finger gets its own colour. Touch with five fingers to clear the canvas.
`fingerpaint -v` prints every touch event the app receives.

The app side is plain Screen code (`apps/fingerpaint.c`): it reads
`SCREEN_PROPERTY_TOUCH_ID` from `SCREEN_EVENT_MTOUCH_TOUCH`, `_MOVE` and
`_RELEASE`, and keeps one stroke per id.

The `mtouch` config that connects it all is short
(`target/mtouch-tactile.conf`):

```
begin mtouch
  driver = virtio
  display = 1
  scaling = /system/tactile/etc/scaling-tactile.conf
  options = index=0,prio=21,stats=/dev/tactile/stats
end mtouch
```

The scaling file maps the device's 32768 x 32768 surface onto the display
(`1280x768:mode=scale`).

### Prove it end to end

Don't trust your eyes: let a script count. `tests/qnx/verify-gestures.sh`
starts `fingerpaint -v`, plays six gestures and compares what the app saw
with what was sent:

```sh
tests/qnx/verify-gestures.sh
```

![the six-gesture check passing](img/screens/05-verify-gestures.png)

Real output, from [qnx-verify-gestures.txt](evidence/qnx-verify-gestures.txt):

```
gestures: tap, 3-finger swipe, pinch, rotate, 10 fingers, circle
fingers per gesture, as the Screen app saw them: 1 3 2 2 10 1   (expected: 1 3 2 2 10 1)
fingers put down: 19, released: 19
frames sent by the host: 97, frames the driver delivered: 97
verify-gestures: PASS
```

> **Checkpoint:** `verify-gestures: PASS`, 97 of 97 frames.

---

## 8. Inside the driver

Now the fun part. Follow one touch through the code.

![Touch sequence](img/diagrams/diagram-3.png)

### 8.1 Finding the device (`src/virtio_pci.c`)

A modern virtio PCI device describes its registers with vendor capabilities
(ID `0x09`) in PCI config space. `vpci_open()` attaches with
`pci_device_find()` / `pci_device_attach()`, walks that list (with a 48-entry
guard against a corrupt list), and for each of the four regions it needs
(common config, notify, ISR, device config) reads the BAR with
`pci_device_read_ba()` and maps it uncached with `mmap_device_memory()`. Then
the standard virtio handshake:

![Virtio transport and virtqueue](img/diagrams/diagram-4.png)

reset → `ACKNOWLEDGE` → `DRIVER` → accept `VIRTIO_F_VERSION_1` →
`FEATURES_OK` → set up queue 0 → `DRIVER_OK`.

The queue lives in memory the device writes to by DMA. QNX gives you that
with `mmap(MAP_PHYS | MAP_ANON)` (physically contiguous, no special ability
needed) and `mem_offset64()` to get the bus address for the device.

### 8.2 Receiving events (`src/virtq.c`)

The input device only writes to the driver. So the driver posts every buffer
once, then loops: pop a used buffer, copy the 8-byte event out, push the
buffer straight back. A full queue is flow control, never an overwrite. The
16-bit ring indices wrap; `tests/test_virtq.c` runs 200 000 events through a
64-entry queue to prove the wrap is right.

### 8.3 Turning events into touches (`src/vinput.c`)

Each event is `{type, code, value}`, the Linux evdev format. Multitouch uses
protocol B:

```
ABS_MT_SLOT 1           # the next values are for slot 1
ABS_MT_TRACKING_ID 7    # a new finger in slot 1 (-1 would mean "lifted")
ABS_MT_POSITION_X 9000
ABS_MT_POSITION_Y 4000
SYN_REPORT              # the frame is complete
```

`vi_parser_feed()` keeps one record per slot and returns 1 on a `SYN_REPORT`
that changed something. That finished frame is the "packet" the Touch DDK
asks about.

### 8.4 Talking to mtouch (`src/mtouch_virtio.c`)

`mtouch_driver_init()` parses options, opens the device, and calls
`mtouch_driver_attach()` with the device's limits and a table of callbacks.
For each frame, the driver calls `mtouch_driver_process_packet()` once, and
the library calls back to read it:

```c
static int is_contact_down(void *packet, uint8_t idx, int *valid, void *arg)
{
    struct vi_frame *f = packet;
    if (idx >= f->nslots)
        return -1;
    *valid = f->c[idx].down;
    return 0;
}
```

The contact id is the slot index. evdev tracking ids grow without bound and
the Touch DDK wants ids below `max_touchpoints`; the slot index is unique,
stable for the life of a touch, and always in range.

### 8.5 Interrupts as pulses

QNX drivers usually take interrupts as messages. The receive thread asks the
kernel to turn the device's interrupt into a pulse on its channel:

```c
SIGEV_PULSE_INIT(&ev, td->coid, td->prio, PULSE_IRQ, 0);
MsgRegisterEvent(&ev, td->coid);
td->iid = InterruptAttachEvent(td->pci.irq, &ev, _NTO_INTR_FLAGS_TRK_MSK);
...
case PULSE_IRQ:
    vpci_read_isr(&td->pci);    /* acknowledge: de-asserts INTx */
    drain(td, t0);
    InterruptUnmask(td->pci.irq, td->iid);
```

The kernel masks the line until `InterruptUnmask()`, so no interrupt storm is
possible while the thread works. A 20 ms timer pulse polls as a safety net,
and takes over if the interrupt never arrives. In the evidence, 97 frames came
by interrupt and 1 by poll, so the interrupt path carries the traffic. The
thread runs at `SCHED_FIFO` priority 21, so touch preempts ordinary work.

### Lessons the first real QNX run taught us

Six problems the documentation does not warn about, each found from a core
dump with `ntox86_64-gdb`. Watch for them in your own drivers:

1. `mtouch` overrides `iofunc_ocb_calloc()`, so the first open of a resource
   manager inside it crashed. Fix: allocate your own OCB.
2. The library calls `get_seq_id` with no packet. Check for `NULL`.
3. `mtouch_driver_params_t` has fields the documentation does not list. Zero
   the whole struct.
4. When the driver process dies, Screen sends apps a close event for the
   *input device*; an app that quits on any close event dies with the driver.
5. SDP 8.0's free licence has no VirtIO display driver: use Screen's virtual
   display and `vncserv`.
6. `mtouch` daemonises itself, which a naive supervisor reads as a crash.

---

## 9. Measure it

```sh
cat /dev/tactile/stats
```

![cat /dev/tactile/stats](img/screens/04-stats.png)

The driver is also a small resource manager (`src/stats.c`). The file shows
frames, events, interrupts versus polls, the most fingers seen, and a
histogram of the time from the interrupt pulse to the end of
`mtouch_driver_process_packet()`, measured with `ClockCycles()`.

Now load every CPU *below* the driver's priority and measure again. One
script on the host does both runs and saves the result:

```sh
tests/qnx/latency-report.sh
```

![latency idle and with every CPU busy](img/gif/term-latency.gif)

![latency idle and with every CPU busy](img/screens/06-latency.png)

Real numbers from [qnx-latency.txt](evidence/qnx-latency.txt), 510 frames each:

| | Mean | p99 | Worst |
|---|---|---|---|
| Idle | 67.1 µs | < 256 µs | 531.9 µs |
| Both CPUs 98% busy at priority 10 (driver at 21) | 73.6 µs | < 256 µs | 1138.5 µs |

On a priority-scheduled kernel the histogram barely moves: the busy loops run
at priority 10, and a touch at priority 21 preempts them. That is the QNX
scheduler doing its job, measured.

Two more things worth trying:

```sh
slog2info | grep -i tactile             # the driver's log lines
echo reset > /dev/tactile/stats         # clear the counters before a measurement
```

To limit how often moves are delivered, add `rate_us=8000` to the options
line (one move every 8 ms). Touch and release are still delivered at once,
and `coalesced` in the stats file counts the moves that were merged.
[reference.md](reference.md) lists every option.

> **Checkpoint:** your idle mean is in the tens of microseconds.

---

## 10. Crash it

```sh
slay tactile-guard mtouch   # stop the normal instance first
start-tactile.sh fault      # the driver crashes every 300 frames
fingerpaint -v &            # an app to watch
# on the host:  host/gesture.py circle --steps 100   (a few times)
cat /tmp/tactile-guard.log
```

![fingerpaint keeps drawing while the driver is crashed and restarted](img/gif/crash-recovery.gif)

`fault=300` makes the driver raise `SIGSEGV` after 300 frames. Only the
`mtouch` process dies; the kernel, Screen and `fingerpaint` keep running.
`tactile-guard` restarts `mtouch` and logs how long it took until
`/dev/tactile/stats` was back:

![the guard log: touch back within milliseconds](img/screens/07-recovery.png)

From [qnx-recovery.txt](evidence/qnx-recovery.txt):

```
guard: /dev/tactile/stats is gone, the driver process died; restart 1
guard: touch back after 6.8 ms (/dev/tactile/stats present)
guard: /dev/tactile/stats is gone, the driver process died; restart 2
guard: touch back after 7.6 ms (/dev/tactile/stats present)
...
```

Touch was back 7 to 12 ms after each of 10 crashes. This is the microkernel
argument for user-space drivers, measured:

![Crash recovery](img/diagrams/diagram-5.png)

One detail for app writers: when the driver process dies, Screen sends apps a
close event for the *input device*. `fingerpaint` checks that the closed
object is its own window before quitting (`apps/fingerpaint.c`). Copy that
check into your own apps.

> **Checkpoint:** the stroke on screen continues across the crash.

---

## 11. Lock it down

`target/secpol-tactile.txt` defines a security policy type that gives the
driver only what it uses, each ability next to the call that needs it:

| Ability | Needed by |
|---|---|
| `io` | `ThreadCtl(_NTO_TCTL_IO)` |
| `interrupt` | `InterruptAttachEvent()` |
| `mem_phys` | `mmap_device_memory()` |
| `pathspace`, `public_channel` | the `/dev/tactile/stats` resource manager |
| `priority` | the priority-21 receive thread |

Compile it into your system policy with `secpolcompile` and start `mtouch`
with `on -T mtouch_tactile_t`. If a policy refuses `priority`, the driver
warns and runs at `mtouch`'s priority instead of failing to start.

(Honest status: the policy is written and reviewed but has not yet been
applied on a booted image; the README's "Known limits" section tracks it.)

---

## 12. Hand the screen to an AI agent

`host/tactile_mcp.py` is a Model Context Protocol server. It gives an AI agent
two abilities: see the guest display, and touch it. Register it with your MCP
client; for Claude Code, put this in `.mcp.json` in the repository:

```json
{"mcpServers": {"tactile": {"command": "python3",
  "args": ["host/tactile_mcp.py", "--qmp", "/tmp/tactile-qmp.sock", "--vnc", "localhost:5900"]}}}
```

Then ask the agent something like "take a screenshot of the QNX guest, then
draw a square in fingerpaint with one finger and clear it with five". It
calls `screenshot`, works out where to touch, and calls `swipe` and
`play_script`.

![an MCP client drawing on the QNX display](img/gif/mcp-agent.gif)

![the JSON-RPC session](img/screens/10-mcp.png)

Tools: `screenshot`, `tap`, `long_press`, `swipe`, `pinch`, `rotate`,
`play_script`, `driver_stats` and `save_test`. Every touch goes through the
device, the driver, `mtouch` and Screen, so this tests the real input path,
not a shortcut.

---

## 13. Record once, replay forever

```sh
tactile-verify -o /data/session.json -s 1280x768 -t 30     # in the guest; draw something
scp -P 2222 root@localhost:/data/session.json .
host/gesture.py --play session.json                        # the same touches, same timing
```

`tactile-verify` reads `mtouch`'s event stream, so it records from any touch
driver. On a board with a real panel, the same command captures a real
person's gestures for replay in the VM. (So far we have recorded in QEMU only.)

---

## 14. Gate a touch UI in CI

`host/tactile_lab.py` turns the guest into a test rig. With the guest from
step 5 still running:

```sh
host/tactile_lab.py tests/lab/cases/*.json --attach /tmp/tactile-qmp.sock,2222,5900
```

For each case it clears `fingerpaint`'s canvas, plays the gesture, and checks:

| Check | Fails when |
|---|---|
| frames | the driver delivered fewer or more frames than were sent |
| touches | the app did not see a touch and a release for every finger |
| fingers | the most fingers down at once differs from the script |
| positions | a touch landed more than 6 px from where the script put it |
| screen | the screen differs from the case's golden screenshot |
| latency | the driver's mean latency is over the case's budget |

The report is in `build/lab/report.md`, with `junit.xml` beside it for your
CI server; the exit status is non-zero if any case failed.

Real report, two QNX 8.0 guests booted by the lab
([pass-2-guests](evidence/lab/pass-2-guests/report.md)):

```
**PASS**: 9 of 9 cases passed in 118 s.
| Case        | Guest  | Frames sent / delivered | Touches / releases | Fingers | Worst position error | Screen vs golden |
| pinch-off-centre | guest0 | 22 / 22 | 2 / 2 (2)  | 2 (2)  | 1.3 px | 0.0% cells differ |
| ten-fingers      | guest1 | 7 / 7   | 10 / 10 (10)| 10 (10)| 1.2 px | 0.0% cells differ |
...
```

![Testing and proof pipeline](img/diagrams/diagram-6.png)

### Break it on purpose

A gate you never saw fail proves nothing. `--inject` restarts `mtouch` with
extra driver options for the run, here a mirrored panel:

```sh
host/tactile_lab.py tests/lab/cases/*.json --attach /tmp/tactile-qmp.sock,2222,5900 --inject invert_x=1
```

The position and screen checks fail, and `build/lab/<case>-diff.png` shows
the golden strokes in grey under the mirrored ones in colour, mismatched cells
in red:

![the lab's diff image for a mirrored panel](evidence/lab/broken-invert-x/swipe-3-diagonal-diff.png)

What the lab caught on QNX 8.0:

| Injected fault | Result | Report |
|---|---|---|
| `invert_x=1` (mirrored panel) | 7 of 8 fail, touches up to 897 px off | [broken-invert-x](evidence/lab/broken-invert-x/report.md) |
| `rate_us=100000` (moves dropped) | 6 of 8 fail on frames | [broken-rate-limit](evidence/lab/broken-rate-limit/report.md) |
| `fault=40` (crash mid-gesture) | the hit case fails: 3 of 5 releases | [fault-injection](evidence/lab/fault-injection/report.md) |

The lab puts the stock configuration back when it ends.

### Add your own case

```sh
host/gesture.py rotate --degrees 90 --save tests/lab/cases/my-rotate.json
host/tactile_lab.py tests/lab/cases/my-rotate.json --attach /tmp/tactile-qmp.sock,2222,5900 --update-golden
```

An AI agent can write cases too: after it has touched the screen through the
MCP server (step 12), its `save_test` tool saves what it sent as
`tests/lab/cases/<name>.json`.

To run without a guest of your own, let the lab boot them: `--image
~/qnx-image/output --guests 2` starts two guests from the same image (QEMU
`-snapshot`, so the image is never written) on free ports, shares the cases
between them, and stops them at the end.

> **Checkpoint:** the stock run passes; the `invert_x=1` run fails with exit
> status non-zero.

---

## 15. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `mtouch: not found` in the image | install **Screen Device Input Utilities** in QNX Software Center, rebuild the image |
| `qemu: 'virtio-multitouch-pci' is not a valid device` | QEMU is older than 8.1; upgrade |
| no `ready:` line in `slog2info` | another process owns the device: `slay tactile-guard mtouch`, then `start-tactile.sh` |
| fingers draw mirrored or rotated | set `swap_xy`, `invert_x` or `invert_y` in the options line |
| `tactile-probe` sees nothing | stop `mtouch` first: the device has one owner |
| VNC screenshot looks stale | take two shots; `vncshot.py` waits for two identical frames |
| latency is high everywhere | the host is overloaded; check its load average, use KVM |
| app quits when the driver crashes | it treats the input device's close event as its own; check the object (step 10) |

More in the README's [Troubleshooting](https://github.com/LSUDOKO/tactile-qnx#troubleshooting).

---

## 16. Where to go next

- Add a pressure or contact-size axis (`ABS_MT_PRESSURE`, `ABS_MT_TOUCH_MAJOR`)
  and report it through the Touch DDK's optional callbacks (already wired;
  QEMU's device just does not advertise them).
- Build for `aarch64le` and run on QEMU's `virt` machine with the mmio
  transport: `-device virtio-multitouch-device`,
  `-global virtio-mmio.force-legacy=false`, and `mmio=ADDR,irq=N` in the
  options ([reference.md](reference.md), Transports).
- Try the mmio transport under the QNX Hypervisor's `vdev virtio-input`.
- Read `trace=1` events in System Profiler to see the interrupt, the driver
  and the app on one timeline.

### What you did

You built a QNX 8.0 driver with `qcc`, loaded it into QNX's own touch stack,
drew with ten fingers, followed one touch from a PCI capability to a Screen
event, measured 67 µs on a priority scheduler, survived a driver crash in
7 ms, and turned it all into a CI gate that catches a broken panel.

The full source, tests and design notes are in the
[repository](https://github.com/LSUDOKO/tactile-qnx). Video:
https://youtu.be/oLbOIdEedxE
