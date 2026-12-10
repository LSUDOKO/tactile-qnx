# Tactile brand notes

## Where the look comes from

Tactile's look is what the driver draws. The demo app, `fingerpaint`, gives
every finger its own colour and leaves a round-ended trail on a near-black
canvas. The mark is two of those trails making a T: one swipe across, one
touch below. The ground colour, the finger colours and the 12-pixel round
stroke are taken from `apps/fingerpaint.c`, so a screenshot of the product
and the brand always match. See `docs/img/qnx-fingerpaint.png`.

## Logo

| File | Use |
|---|---|
| `docs/img/logo-mark.svg` | the mark alone: favicon, avatar, small sizes |
| `docs/img/logo.svg` | mark and name, dark text, for light backgrounds |
| `docs/img/logo-on-dark.svg` | mark and name, light text, for dark backgrounds |
| `docs/img/logo.png` | 1024 px wide, transparent, dark text |
| `docs/img/logo-dark-bg.png` | on the brand's dark ground |
| `docs/img/banner.svg`, `banner.png` | 1280 x 640, top of the README and social preview |

The name in the logo is Space Grotesk SemiBold converted to outlines, so the
SVG files need no font.

- **Clear space:** keep at least the width of the mark's stem (13 units on
  its 64-unit grid, about a fifth of the mark's height) free on every side.
- **Smallest size:** the mark at 16 px; mark and name at 20 px high.
- **One colour:** when colour is not available, draw both strokes in the
  text colour.
- **Do not** rotate or stretch it, change the two stroke colours, add a
  shadow, glow or outline, close the gap between the strokes, or place it on
  a busy photo. Do not put another logo inside or against it.

## Colour

| Role | Hex | From |
|---|---|---|
| Ground | `#101418` | the `fingerpaint` canvas |
| Text on the ground | `#f2f4f7` | |
| Secondary text on the ground | `#9aa4b2` | |
| Text on light | `#101418` | |
| Finger 1, the mark's bar | `#ff5a5f` | `palette[0]` |
| Finger 2 | `#3ecf8e` | `palette[1]` |
| Finger 3, the mark's stem | `#4ea1ff` | `palette[2]` |
| Finger 4 | `#ffc145` | `palette[3]` |
| Finger 5 | `#c77dff` | `palette[4]` |
| Fingers 6 to 10 | `#00d1d1` `#ff8c42` `#f15bb5` `#9ef01a` `#e0e0e0` | `palette[5..9]` |

The finger colours always mean "a finger". Use them for trails, contacts and
per-finger data, in palette order, and not as decoration. One finger colour
per thing; most of any layout is the ground and the two text colours.

## Type

| Use | Typeface | Licence |
|---|---|---|
| Name, headings | Space Grotesk (SemiBold for the name, Medium or Regular below it) | SIL Open Font License 1.1 |
| Code, commands, file names | JetBrains Mono | SIL Open Font License 1.1 |

Sentence case. No tracked-out capitals.

## The architecture drawing

`docs/img/architecture.excalidraw` is the editable source (open it at
excalidraw.com). `architecture-excalidraw.png` and `.svg` are exports of it.
The SVG refers to Excalidraw's hand-drawn fonts by URL, so use the PNG where
web fonts are blocked, such as a README on GitHub.

## Other marks

QNX and QEMU are other organisations' marks. Tactile may show them, unaltered,
only to say what it runs on. They are never part of Tactile's logo. QNX is a
trademark of BlackBerry Limited; Tactile is not affiliated with it.
