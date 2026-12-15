# Tactile reference

Everything you can set, read or run. For a guided first run, see
[codelab.md](codelab.md).

## Driver options

Set them in the `options =` line of the `mtouch` config, comma separated.
`install.sh` puts the config at `/data/tactile/etc/mtouch-tactile.conf`.

| Option | Default | Meaning |
|---|---|---|
| `index=N` | 0 | Which virtio-input PCI device to use, counting from 0. |
| `mmio=ADDR` | off | Use the virtio-mmio device whose registers are at this physical address, instead of PCI. See [Transports](#transports). |
| `irq=N` | none | Interrupt of the mmio device. Without it the driver polls every 2 ms. |
| `prio=N` | 21 | Priority of the receive thread (`SCHED_FIFO`). If the priority is refused, the driver logs a warning and runs at `mtouch`'s priority. |
| `poll=MS` | 0 | Poll every MS milliseconds and do not use the interrupt. With 0 the driver waits for the interrupt and also polls every 20 ms as a safety net. |
| `rate_us=N` | 0 | Deliver at most one move frame every N microseconds. A touch or a release is never delayed. Moves inside the interval are merged, so the newest position is the one delivered. |
| `stats=PATH` | `/dev/tactile/stats` | Where to register the stats file. `none` turns it off. |
| `swap_xy=1` | off | Swap the axes, for a panel mounted sideways. Applied before the inversions. |
| `invert_x=1`, `invert_y=1` | off | Mirror an axis. |
| `trace=1` | off | Insert one kernel trace event per packet (see [Tracing](#tracing)). |
| `verbose=1` | off | Log every frame to slogger2 at severity `DEBUG1`. |
| `fault=N` | off | Crash on purpose after N frames, to demonstrate recovery. |

`mtouch` can also change the event rate at run time through the Touch DDK
(`min_event_interval` in the config, in microseconds). The driver advertises
`MTOUCH_CAPABILITIES_RATE_SET` and applies the new interval at once.

## Transports

| Transport | Where devices appear this way | How to select it |
|---|---|---|
| virtio-pci (modern) | QEMU x86 `q35` and `pc` machines: `-device virtio-multitouch-pci` | default; `index=N` picks among several |
| virtio-mmio, version 2 | QEMU Arm `virt` and x86 `microvm`: `-device virtio-multitouch-device` with `-global virtio-mmio.force-legacy=false`; the QNX Hypervisor's `vdev virtio-input loc ADDR intr IRQ` | `mmio=ADDR,irq=N` |

Both use the same virtqueue, parser and Touch DDK code. A version 1
("legacy") mmio device is refused with a log line that says so.
The mmio transport is tested against QEMU's device on `microvm`
(`tests/e2e/mmio_init.c`); it has not been run on Arm or on the QNX
Hypervisor yet. `tactile-probe -m ADDR [-i IRQ]` checks an mmio device
without `mtouch`.

## What the driver reports to mtouch

The driver reads the device's axis list at start and advertises only what
the device has.

| Device axis (evdev) | Touch DDK capability | Reported as |
|---|---|---|
| `ABS_MT_SLOT`, `ABS_MT_TRACKING_ID` | `CONTACT_ID`, `CONTACT_COUNT` | contact id = slot number |
| `ABS_MT_POSITION_X/Y` | `COORDS` | device units from 0, after `swap_xy` / `invert_*` |
| `ABS_MT_PRESSURE` | `PRESSURE` | device units from 0 |
| `ABS_MT_TOUCH_MAJOR` | `WIDTH` | device units from 0 |
| `ABS_MT_TOUCH_MINOR` | `HEIGHT` | device units from 0; equals the width when the device has no minor axis |
| `ABS_MT_ORIENTATION` | `ORIENTATION` | device units from the axis minimum |
| every frame | `SEQ_ID` | frame number, starting at 1 |

QEMU's `virtio-multitouch-pci` has position only. The other axes matter when
a host touchscreen is passed through with `virtio-input-host-pci`, or on
another hypervisor's virtio-input device. `tactile-probe` prints the axes a
device has.

## The stats file

```sh
cat /dev/tactile/stats            # read
echo reset > /dev/tactile/stats   # clear the counters (root only)
```

Layout (the numbers below are an example of the format, not a measurement):

```
device      QEMU Virtio MultiTouch
slots       11
surface     32768 x 32768
irq         11
interrupts  118
polls       2
events      1404
frames      120
ignored     0
max_down    10
event_rate  unlimited
coalesced   0
resets      0
start_us    4200
latency_us  mean 13.6 max 140.0  (pulse received -> mtouch_driver_process_packet() done)
percentile  p50 < 16 us, p99 < 32 us
  <     16 us  100
  <     32 us  19
  <    256 us  1
```

| Field | Meaning |
|---|---|
| `irq` | Interrupt line in use, or `-1 (polling)`. |
| `interrupts`, `polls` | Wake-ups by interrupt, and timer polls that found events. |
| `events`, `frames` | Raw virtio-input events read, and packets given to `mtouch`. |
| `ignored` | Events the parser skipped (for example `BTN_TOUCH`). Not cleared by `reset`. |
| `max_down` | Most fingers down at once. |
| `event_rate` | Current rate limit. |
| `coalesced` | Move frames merged by the rate limit. |
| `resets` | Device resets the driver recovered from. Not cleared by `reset`. |
| `start_us` | Time from `mtouch_driver_init()` entry to ready. |
| `latency_us` | Time from the interrupt pulse being received to `mtouch_driver_process_packet()` returning, measured with `ClockCycles()`. |
| `percentile` | Upper bound of the histogram bucket that holds the 50th and 99th percentile. |
| histogram | One line per power-of-two bucket that has samples. |

To compare two conditions (for example idle and loaded), write `reset`, run
the gesture, and read the file.

## Logging

The driver logs to slogger2, the QNX system logger:

```sh
slog2info -b tactile          # or: slog2info | grep tactile:
```

The driver is a library inside `mtouch`, so it uses `mtouch`'s own slogger2
buffer when there is one; each line then starts with `tactile:` and
`slog2info | grep tactile:` finds them. Otherwise it registers a buffer set
named `tactile`. If slogger2 cannot be reached, messages go to `mtouch`'s
stderr.

| Severity | Used for |
|---|---|
| `CRITICAL` | The driver is about to stop: fault injection, or a device reset that failed. |
| `ERROR` | Start-up failed, or the device asked for a reset. |
| `WARNING` | Running in a reduced way: priority refused, interrupt not available, stats file not registered. |
| `INFO` | The ready line with device name, slots, surface, interrupt and start time. |
| `DEBUG1` | One line per frame, with `verbose=1`. In `mtouch`'s own buffer these lines also need `mtouch -v`, because the buffer's verbosity is `mtouch`'s. |

## Tracing

With `trace=1` the driver inserts a kernel trace event for every packet,
using `trace_logi()`: class `USER`, event code `_NTO_TRACE_USERFIRST + 100`,
first value the frame number, second value the latency in microseconds.
Capture a trace with `tracelogger` and open it in the IDE's System Profiler,
or print it with `traceprinter`, where the events are labelled `USREVENT`.
This shows each touch packet on the same timeline as the scheduler, so you
can see what ran between the interrupt and the app.

## Recovery

| What happens | What the driver does |
|---|---|
| The device sets `DEVICE_NEEDS_RESET` (virtio spec 2.1.2) | Lifts every finger so no touch stays stuck, resets and re-initialises the device, and carries on. Counted in `resets`. Checked on every timer tick. |
| Re-initialising fails | Logs at `CRITICAL` and exits, so the supervisor restarts `mtouch`. |
| The driver crashes | Only the `mtouch` process dies. `tactile-guard` restarts it and logs the time until the stats file is back. |
| The interrupt never fires | The timer poll delivers the events. `polls` counts them. |

## Tools on the target

| Tool | Use |
|---|---|
| `tactile-probe [-d index \| -m ADDR [-i IRQ]] [-n frames] [-p]` | Finds the device without `mtouch`, prints its name, axes and live events. `-p` polls instead of using the interrupt. Stop `mtouch` first: the device has one owner. |
| `tactile-guard [-d] -w PATH -l LOG -- command...` | Runs a command, restarts it when it dies, and logs how long each recovery took. `-d` is for a command that puts itself in the background, as `mtouch` does: the guard then follows PATH, checking every millisecond. |
| `tactile-verify [-f path] [-t seconds] [-q]` | Reads `mtouch`'s event stream (`mtouch -r`) and prints one line per finished gesture. |
| `tactile-verify -o FILE -s WxH` | Also records the session as a gesture script with timing. `-s` is the size of the touch area as `mtouch` reports it. Works with any touch driver, so a session can be recorded on a real panel. Ctrl-C ends the recording. |
| `fingerpaint` | Screen app: one coloured trail per finger; five fingers clear the canvas. |
| `start-tactile.sh [fault]` | Starts `mtouch` with Tactile under `tactile-guard`. |
| `load.sh start\|stop` | Busy loops on every CPU, below the driver's priority. |

## Tools on the host

```sh
host/make-image.sh [image-dir]                # QNX image with Screen, vncserv, mtouch and Tactile at boot
host/run-qemu.sh [--dry-run] <image-dir>      # boot a QNX image with a touch device
host/vncshot.py HOST:PORT out.png             # a picture of the QNX display, from its VNC server
host/gesture.py tap|swipe|pinch|rotate|fingers|circle [options]
host/gesture.py --play FILE [--repeat N]      # play a gesture script
host/gesture.py pinch --save FILE             # write a built-in gesture as a script
host/tactile_mcp.py --qmp SOCKET              # MCP server for AI agents (stdio)
host/tactile_lab.py CASES... --attach SOCK,SSH,VNC | --image DIR [--guests N]
                    [--inject OPTS] [--update-golden] [--out DIR]   # touch HMI regression lab
tests/qnx/verify-gestures.sh                  # play six gestures, check what mtouch saw
tests/qnx/latency-report.sh                   # idle and loaded latency into docs/evidence/
```

### MCP server for AI agents

`host/tactile_mcp.py` speaks the Model Context Protocol over stdio and talks
to the guest through QEMU's QMP socket. It needs only Python's standard
library. Register it with an MCP client:

```json
{"mcpServers": {"tactile": {"command": "python3",
  "args": ["host/tactile_mcp.py", "--qmp", "/tmp/tactile-qmp.sock", "--vnc", "localhost:5900"]}}}
```

| Tool | What it does |
|---|---|
| `screenshot` | The guest display as a PNG. With `--vnc HOST:PORT` it comes from the guest's VNC server, which is what a QNX 8.0 guest needs; without, from QEMU's display (QMP `screendump`). |
| `tap`, `long_press` | One finger at `x`, `y`. |
| `swipe` | From `x1,y1` to `x2,y2` with 1 to 10 fingers. |
| `pinch`, `rotate` | Two fingers around a centre. |
| `play_script` | Any multi-finger gesture, as script frames. |
| `driver_stats` | The driver's stats file, read over ssh. Set `TACTILE_SSH`, for example `ssh -p 2222 root@localhost`, where the server runs. |
| `save_test` | Saves every touch sent so far in the session as `tests/lab/cases/<name>.json`, a case the regression lab replays. `name` is 1 to 48 lower-case letters, digits or dashes; an existing case is replaced only with `overwrite: true`. Empties the session. |

Coordinates are fractions of the screen, `0,0` at the top left. Bad input
comes back as a tool error the agent can read and correct; nothing is sent
to the guest in that case. The touches travel the same path as a finger:
QEMU's device, the Tactile driver, `mtouch`, Screen, the app.

### Regression lab

`host/tactile_lab.py` replays lab cases into QNX guests and checks the result.
A case is a gesture script with optional `name` (default: the file name),
`description` and `max_mean_latency_us`. Cases live in `tests/lab/cases/`,
their golden screenshots in `tests/lab/golden/<name>.png`.

| Option | Meaning |
|---|---|
| `--attach QMP,SSHPORT,VNCPORT` | Use a running guest; repeat for several. |
| `--image DIR --guests N` | Boot N guests from `DIR` with `run-qemu.sh` (`TACTILE_SNAPSHOT=1`, 1 GB each, free ports from 2232/5932), and stop them at the end. |
| `--inject OPTS` | Restart `mtouch` with these driver options added, for example `invert_x=1`, `rate_us=100000` or `fault=40`. With `--attach` the stock configuration is put back afterwards. |
| `--update-golden` | Write each case's screenshot as its golden. |
| `--out DIR` | Where the report goes (default `build/lab`): `report.md`, `junit.xml`, and per case `<name>.png`, `<name>.log` (app log and driver stats), `<name>-diff.png` on a screen mismatch, and `guestN-guard.log` if the driver was restarted. |
| `--unit` | The host-side checks, no guest needed (part of `make test`). |

Checks per case: `clean` (blank canvas before), `frames` (stats frames equal
frames sent), `touches` (one touch and one release per finger, from
`fingerpaint -v`), `fingers` (most down at once), `positions` (each touch
within 6 px), `screen` (at most 2% of inked 16-px cells differ from the
golden, one-cell tolerance), and `latency` (mean under the case's budget).
In the guest the lab runs one `fingerpaint -v` and its own `tactile-guard`,
with its files in `/dev/shmem`. Exit status 1 if any case failed.

### Gesture scripts

A script is a JSON file a person or a UI test can write:

```json
{"interval": 0.016, "frames": [
  {"0": [0.45, 0.5], "1": [0.55, 0.5]},
  {"0": [0.38, 0.5], "1": [0.62, 0.5]},
  {"0": [0.28, 0.5]}
]}
```

Each frame lists the fingers that are down, as slot number to `[x, y]` in
fractions of the surface. A finger that appears is put down, one that stays
is moved, one that is missing is lifted, and whatever is left at the end is
lifted. `interval` is the time between frames in seconds. Examples are in
[`host/gestures/`](../host/gestures/).

A recorded script also has `"times"`: one entry per frame, in milliseconds
from the start. Playback then keeps the recorded rhythm; a pause longer than
5 seconds is shortened to 5.

## The QNX image

`host/make-image.sh` wraps `mkqnximage` and writes three files in the image
folder's `local/snippets/`:

| Snippet | What it adds |
|---|---|
| `system_files.custom` | Screen with its software renderer, `vncserv`, `mtouch` and their libraries from the SDP; the Tactile build under `/system/tactile` and `libmtouch-virtio.so` in `/system/lib` |
| `post_start.custom` | at boot: `screen -c .../graphics.conf` (the virtual display), `vncserv`, then `start-tactile.sh` |
| `profile.custom` | `/system/tactile/bin` on the login `PATH` |

Screen's configuration is the SDP's own `graphics-virtual-display.conf`: one
virtual display, 1280 x 768, software rendering. QNX SDP 8.0 has no VirtIO
display driver in the free licence's package list, which is why the image
does not use `mkqnximage --graphics=yes`.

`host/run-qemu.sh` environment: `TACTILE_QMP` (QMP socket),
`TACTILE_SSH_PORT` (default 2222), `TACTILE_VNC_PORT` (default 5900),
`TACTILE_SLOT` (PCI slot of the touch device), and `TACTILE_GPU` with
`TACTILE_DISPLAY` to add a QEMU display device for an image that has a
driver for one, `TACTILE_MEM` (default 2G), and `TACTILE_SNAPSHOT=1` to never
write the disk image (QEMU `-snapshot`), so several guests can share it.

A build installed with `target/install.sh` under `/data/tactile` takes
precedence over the one in the image, so a driver change needs no image
rebuild.

## Known limits

- `mtouch`'s raw event file (`mtouch -r`, `/dev/mtouch/touch_display0`), seen
  on QNX 8.0: for a packet with three or more fingers it repeats the second
  finger's event in place of the later ones. Counts of touches, moves and
  releases are right; ids and positions beyond the second finger are not.
  Screen apps receive every finger. This affects `tactile-verify` and
  recordings made with `tactile-verify -o` for gestures of three or more
  fingers.
- With a rate limit, `frames` plus `coalesced` can exceed the frames sent: a
  held move that is delivered later counts in both.
- The virtio-mmio transport, the optional axes, device-reset recovery and the
  security policy have not been run on QNX yet.
- After the driver process dies, `mtouch` starts again with no fingers down:
  a finger that was down at the crash never gets its release (seen in the
  regression lab's fault-injection run).
- The regression lab's `touches` and `positions` checks read `fingerpaint`'s
  log; `frames`, `screen` and `latency` work with any Screen app. It expects
  the `make-image.sh` layout (`/system/tactile`), and on an attached guest it
  leaves its own `tactile-guard` and `fingerpaint -v` running.

## Packaging

```sh
make dist      # build/tactile-<version>-<arch>.tar.gz
```

Copy the archive to the target, unpack it, and run `sh install.sh .` in the
unpacked folder. Set `PREFIX` to install somewhere other than `/data/tactile`.
