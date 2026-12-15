# Codelab: your first QNX 8.0 touch driver, on QEMU

In this codelab you build and run Tactile, a multitouch driver for QNX 8.0
written with the Touch DDK. You will boot QNX in QEMU with a virtual
touchscreen, load the driver into `mtouch`, draw with several fingers, and
then look inside: how the driver finds a PCI device, receives events through
a virtqueue, turns them into touch frames, and survives its own crash.

**Time:** about 90 minutes. **Level:** you know C; no driver experience needed.

## What you need

- A Linux PC (x86_64), with KVM if possible.
- QNX SDP 8.0 with a free non-commercial license from
  [myQNX](https://www.qnx.com/products/everywhere/). Install it with QNX
  Software Center; on Arch or other non-Ubuntu hosts, an Ubuntu 24.04
  container (distrobox) works well.
- QEMU 8.1 or newer, which adds the `virtio-multitouch-pci` device.
- A VNC viewer to watch the QNX display (optional; `host/vncshot.py` takes
  pictures without one).
- This repository: `git clone https://github.com/LSUDOKO/tactile-qnx`.

## 1. Check the parts that need no QNX

Everything that is not a QNX call is tested on the host. Run it first so you
know the tree is good:

```sh
make test        # parser, virtqueue, driver glue, supervisor, gesture encoding
make check-qnx   # type-check the QNX sources against header stand-ins
make e2e         # QEMU's touch device feeding our parser in a tiny Linux guest
```

The last one is worth a look. `tests/e2e/run.py` boots a Linux kernel in QEMU
with `-device virtio-multitouch-pci`, plays six gestures through QEMU's QMP
socket, and checks that our parser (`src/vinput.c`, the same file the QNX
driver uses) sees every frame:

```
e2e: guest name='QEMU Virtio MultiTouch' slots=11 (accel=kvm)
  PASS  pinch           sent  22 frames, guest parsed  22, max fingers 2
  PASS  ten-fingers     sent   7 frames, guest parsed   7, max fingers 10
```

## 2. Build the driver

```sh
source ~/qnx800/qnxsdp-env.sh
make
ls build/x86_64
# libmtouch-virtio.so  tactile-probe  tactile-guard  tactile-verify  fingerpaint
```

`mtouch` loads drivers by name: `driver = virtio` in its config means
`libmtouch-virtio.so`. That is the whole naming contract.

## 3. Make a QNX image and boot it with a touch device

The base SDP install lacks the touch service. In the QNX Software Center,
open the **Available** tab, search for `Device Input`, and install
**QNX SDP 8.0 Screen Device Input Utilities**. Then:

```sh
host/make-image.sh ~/qnx-image          # in the shell where qnxsdp-env.sh is sourced
host/run-qemu.sh ~/qnx-image/output     # on the host, where QEMU is installed
```

`make-image.sh` runs `mkqnximage` and adds, through its `local/snippets`
files, everything touch needs: Screen, QNX's VNC server, `mtouch`, and the
Tactile build. `run-qemu.sh` boots the image with `-device
virtio-multitouch-pci`, a QMP socket for scripted gestures, and port
forwards for ssh (2222) and VNC (5900). Run it with `--dry-run` to see the
QEMU command line.

There is no QEMU window. QNX SDP 8.0 has no VirtIO display driver in the free
licence's packages, so Screen runs on its **virtual display** with the
software renderer, and QNX's own VNC server shows it. Open it with any VNC
viewer at `localhost:5900`, or take a picture:

```sh
host/vncshot.py localhost:5900 screen.png
```

## 4. Look at what is running

```sh
ssh -p 2222 root@localhost
pidin ar | grep -E "screen|vncserv|mtouch|tactile"
cat /dev/tactile/stats
slog2info | grep -i tactile
```

You should see Screen, `vncserv`, `tactile-guard` and `mtouch`. The driver's
start line in the system log looks like this:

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

## 5. Draw

In the guest:

```sh
fingerpaint &
```

On the host:

```sh
host/gesture.py pinch
host/gesture.py fingers --count 10
host/gesture.py circle
host/vncshot.py localhost:5900 screen.png
```

Each finger gets its own colour in `fingerpaint`. Touch with five fingers to
clear the canvas. `fingerpaint -v` prints every touch event the app receives.

The `mtouch` config that connects it all is short:

```
begin mtouch
  driver = virtio
  display = 1
  scaling = /system/tactile/etc/scaling-tactile.conf
  options = index=0,prio=21,stats=/dev/tactile/stats
end mtouch
```

`mtouch` loads drivers by name: `driver = virtio` means
`libmtouch-virtio.so`. The scaling file maps the device's 32768 x 32768
surface onto the display (`1280x768:mode=scale`).

To check the whole path without watching the screen, run
`tests/qnx/verify-gestures.sh` on the host. It starts `fingerpaint -v`, plays
six gestures, and passes when the app saw the right number of fingers for
each, every finger was released, and the driver delivered every frame.

## 6. Inside the driver

### Finding the device (`src/virtio_pci.c`)

A modern virtio PCI device describes its registers with vendor capabilities
(ID `0x09`) in PCI config space. `vpci_open()` walks that list, and for each
of the four regions it needs (common config, notify, ISR, device config) it
reads the BAR with `pci_device_read_ba()` and maps it with
`mmap_device_memory()`. Then the standard handshake: reset, `ACKNOWLEDGE`,
`DRIVER`, accept `VIRTIO_F_VERSION_1`, `FEATURES_OK`, set up queue 0,
`DRIVER_OK`.

The queue lives in memory the device writes to by DMA. QNX gives you that
with `mmap(MAP_PHYS | MAP_ANON)` (physically contiguous, no special ability
needed) and `mem_offset64()` to get the physical address for the device.

### Receiving events (`src/virtq.c`)

The input device only writes to the driver. So the driver posts every buffer
once, and then loops: pop a used buffer, copy the 8-byte event out, push the
buffer straight back. The 16-bit ring indices wrap; `tests/test_virtq.c`
runs 200 000 events through a 64-entry queue to prove the wrap is right.

### Turning events into touches (`src/vinput.c`)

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

### Talking to mtouch (`src/mtouch_virtio.c`)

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

### Interrupts as pulses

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
possible while the thread works. A timer pulse polls as a safety net, and
takes over completely if the interrupt never arrives. The thread runs at
`SCHED_FIFO` priority 21, so touch input preempts ordinary work.

## 7. Measure it

```sh
cat /dev/tactile/stats
```

The driver is also a small resource manager. The file shows frames, events,
interrupts versus polls, the most fingers seen, and a histogram of the time
from the interrupt pulse to the end of `mtouch_driver_process_packet()`,
measured with `ClockCycles()`.

Now load every CPU below the driver's priority and measure again. One script
on the host does both runs and saves the result:

```sh
tests/qnx/latency-report.sh
```

On a priority-scheduled kernel the histogram should barely move: the busy
loops run at priority 10, and a touch at priority 21 preempts them. On the
author's machine: mean 67 µs idle, mean 74 µs with both CPUs 98% busy.

Two more things worth trying here:

```sh
slog2info | grep -i tactile             # the driver's log lines
echo reset > /dev/tactile/stats         # clear the counters before a measurement
```

To limit how often moves are delivered, add `rate_us=8000` to the options
line (one move every 8 ms). Touch and release are still delivered at once,
and `coalesced` in the stats file counts the moves that were merged.
[reference.md](reference.md) lists every option.

## 8. Crash it

```sh
slay tactile-guard mtouch   # stop the normal instance first
start-tactile.sh fault      # the driver crashes every 300 frames
fingerpaint -v &            # an app to watch
cat /tmp/tactile-guard.log  # after playing a few gestures from the host:
                            #   host/gesture.py circle --steps 100
```

`fault=300` makes the driver raise `SIGSEGV` after 300 frames. Only the
`mtouch` process dies; Screen and `fingerpaint` keep running. `tactile-guard`
restarts `mtouch` and logs how long it took until `/dev/tactile/stats` was
back: 7 to 12 ms on the author's machine. This is the microkernel argument
for user-space drivers, measured.

One detail for app writers: when the driver process dies, Screen sends apps a
close event for the *input device*. An app that quits on any close event dies
with the driver. `fingerpaint` checks that the closed object is its own
window (`apps/fingerpaint.c`).

## 9. Lock it down

`target/secpol-tactile.txt` defines a security policy type that gives the
driver only what it uses: `io` for `ThreadCtl()`, `interrupt` for
`InterruptAttachEvent()`, `mem_phys` for `mmap_device_memory()`, `pathspace`
and `public_channel` for the stats file, and `priority` for its thread.
Compile it into your system policy with `secpolcompile` and start `mtouch`
with `on -T mtouch_tactile_t`.

## 10. Hand the screen to an AI agent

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
`play_script`. Every touch goes through the device, the driver, `mtouch` and
Screen, so this tests the real input path, not a shortcut.

## 11. Record once, replay forever

```sh
tactile-verify -o /data/session.json -s 1280x768 -t 30     # in the guest; draw something
scp -P 2222 root@localhost:/data/session.json .
host/gesture.py --play session.json                        # the same touches, same timing
```

`tactile-verify` reads `mtouch`'s event stream, so it records from any touch
driver. On a board with a real panel, the same command captures a real
person's gestures for replay in the VM.

## 12. Gate a touch UI in CI

`host/tactile_lab.py` turns the guest into a test rig. With the guest from
step 3 still running (QMP socket, SSH on 2222, VNC on 5900):

```sh
host/tactile_lab.py tests/lab/cases/*.json --attach /tmp/tactile-qmp.sock,2222,5900
```

For each case it clears `fingerpaint`'s canvas, plays the gesture, and checks
that the driver delivered every frame, the app saw a touch and a release for
every finger, each touch landed within 6 px of where the script put it, and
the screen matches the case's golden screenshot. The report is in
`build/lab/report.md`, with `junit.xml` beside it for your CI server; the
exit status is non-zero if any case failed.

Now break the driver on purpose and watch the gate catch it. `--inject`
restarts `mtouch` with extra driver options for the run, here a mirrored
panel:

```sh
host/tactile_lab.py tests/lab/cases/*.json --attach /tmp/tactile-qmp.sock,2222,5900 --inject invert_x=1
```

The position and screen checks fail, and `build/lab/<case>-diff.png` shows
the golden strokes in grey under the mirrored ones. Try `--inject
rate_us=100000` (frames go missing) or `--inject fault=40` (the driver
crashes on a case's 40th frame; the case it hits loses releases, and
`build/lab/guest0-guard.log` shows how fast touch came back). The lab puts
the stock configuration back when it ends.

Add a case of your own from any gesture script, record its golden once, then
run it like the others:

```sh
host/gesture.py rotate --degrees 90 --save tests/lab/cases/my-rotate.json
host/tactile_lab.py tests/lab/cases/my-rotate.json --attach /tmp/tactile-qmp.sock,2222,5900 --update-golden
```

An AI agent can write cases too: after it has touched the screen through the
MCP server (step 10), its `save_test` tool saves what it sent as
`tests/lab/cases/<name>.json`.

To run without a guest of your own, let the lab boot them: `--image
~/qnx-image/output --guests 2` starts two guests from the same image (QEMU
`-snapshot`, so the image is never written) on free ports, shares the cases
between them, and stops them at the end.

## Where to go next

- Add a pressure or contact-size axis (`ABS_MT_PRESSURE`, `ABS_MT_TOUCH_MAJOR`)
  and report it through the Touch DDK's optional callbacks.
- Build for `aarch64le` and run on QEMU's `virt` machine with the mmio
  transport: `-device virtio-multitouch-device`,
  `-global virtio-mmio.force-legacy=false`, and `mmio=ADDR,irq=N` in the
  options (`docs/reference.md`, Transports).
- Try the mmio transport under the QNX Hypervisor's `vdev virtio-input`.

The full source, tests and design notes are in the
[repository](https://github.com/LSUDOKO/tactile-qnx).
