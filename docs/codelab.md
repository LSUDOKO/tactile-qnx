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
- QEMU 8.1 or newer, which adds the `virtio-multitouch-pci` device, with the
  virtio GPU and SDL or GTK display packages installed.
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

## 3. Make a QNX image and boot it with a touchscreen

`mkqnximage` generates a QEMU image with Screen:

```sh
mkdir -p ~/qnx-image && cd ~/qnx-image
mkqnximage --type=qemu --arch=x86_64 --graphics=yes \
           --ssh-ident=$HOME/.ssh/id_ed25519.pub --build
ls output/
```

Now boot that image with our launcher, which adds the touch device, a virtio
GPU and a QMP socket for scripted gestures:

```sh
cd ~/tactile-qnx
host/run-qemu.sh ~/qnx-image/output
```

The script finds the IFS and disk image in `output/`. If your release names
them differently, set `TACTILE_IFS` and `TACTILE_DISK`. Run it with
`--dry-run` to see the full QEMU command line.

`--ssh-ident` installs your public key for root, so the `ssh` and `scp`
commands below need no password.

If the guest does not boot or ssh does not answer, the image may expect a
different machine setup. Run `mkqnximage --run` once, copy the QEMU command
it starts, and add the two things Tactile needs:

```
-device virtio-multitouch-pci,disable-legacy=on
-qmp unix:/tmp/tactile-qmp.sock,server=on,wait=off
```

## 4. Install and probe

The image keeps `/system` read-only, so Tactile installs under `/data`:

```sh
ssh -p 2222 root@localhost mkdir -p /data/tmp-tactile
scp -P 2222 -r build/x86_64 target/* root@localhost:/data/tmp-tactile/
ssh -p 2222 root@localhost sh /data/tmp-tactile/install.sh /data/tmp-tactile
```

In the guest, check the device before involving `mtouch`:

```sh
export PATH=/data/tactile/bin:$PATH
tactile-probe -n 5
```

`tactile-probe` finds PCI device `1af4:1052` (virtio-input), reads its name
and axis ranges from the device config, and prints the first five frames you
touch. QEMU reports a slot range of 0 to 10, which means **11** slots: the
maximum is an index, not a count.

## 5. Run it

```sh
start-tactile.sh
fingerpaint &
```

`start-tactile.sh` starts `mtouch -r -c /data/tactile/etc/mtouch-tactile.conf`
under `tactile-guard`. The config is short (set `display` to the display id in your graphics.conf):

```
begin mtouch
  driver = virtio
  display = 1
  scaling = /data/tactile/etc/scaling-tactile.conf
  options = index=0,prio=21,stats=/dev/tactile/stats
end mtouch
```

The scaling file maps the device's 32768 x 32768 surface onto the display
(`1280x800:mode=scale`). Draw in the QEMU window with a touchscreen, or from
the host:

```sh
host/gesture.py pinch
host/gesture.py fingers --count 10
```

To check the whole path without watching the screen, run
`tests/qnx/verify-gestures.sh` on the host: it reads `mtouch`'s own event
stream in the guest with `tactile-verify` while it plays six gestures, and
passes when every gesture arrives with the right number of fingers.

Each finger gets its own colour in `fingerpaint`. Touch with five fingers to
clear the canvas.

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

Now load every CPU below the driver's priority and look again:

```sh
load.sh start
host/gesture.py circle          # on the host
cat /dev/tactile/stats
load.sh stop
```

On a priority-scheduled kernel the histogram should barely move: the busy
loops run at priority 10, and a touch at priority 21 preempts them.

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
slay mtouch                 # stop the normal instance first
start-tactile.sh fault      # the driver crashes every 300 frames
host/gesture.py circle      # repeat a few times
cat /tmp/tactile-guard.log
```

`fault=300` makes the driver raise `SIGSEGV` after 300 frames. Only the
`mtouch` process dies; Screen and `fingerpaint` keep running. `tactile-guard`
restarts `mtouch` and logs how long it took until `/dev/tactile/stats` was
back. This is the microkernel argument for user-space drivers, measured.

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
  "args": ["host/tactile_mcp.py", "--qmp", "/tmp/tactile-qmp.sock"]}}}
```

Then ask the agent something like "take a screenshot of the QNX guest, then
draw a square in fingerpaint with one finger and clear it with five". It
calls `screenshot`, works out where to touch, and calls `swipe` and
`play_script`. Every touch goes through the device, the driver, `mtouch` and
Screen, so this tests the real input path, not a shortcut.

## 11. Record once, replay forever

```sh
tactile-verify -o /data/session.json -s 1280x800 -t 30     # in the guest; draw something
scp -P 2222 root@localhost:/data/session.json .
host/gesture.py --play session.json                        # the same touches, same timing
```

`tactile-verify` reads `mtouch`'s event stream, so it records from any touch
driver. On a board with a real panel, the same command captures a real
person's gestures for replay in the VM.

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
