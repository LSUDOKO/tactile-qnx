# Tactile hands

A drawn human hand for showing touch gestures: the back of a hand seen from above, resting on glass. The site's "See it work" section and the opening of the hero use it. It is plain SVG built by a small script, with no dependencies.

| File | What it is |
|---|---|
| `hand.js` | The rig. `window.TactileHand = { create, place, solve, DIGITS }`. |
| `hand-right-open.svg` | A still of the right hand, fingers spread, as `hand.js` draws it (600 x 520). Regenerate it from `hand.js` rather than editing it. |

## Use

```html
<svg viewBox="0 0 600 520"><g id="hands"></g></svg>
<script src="hand.js"></script>
<script>
  const hand = TactileHand.create(document.getElementById('hands'), { side: 'R' });  // or 'L'

  // Put the thumb and index on two points; place() finds the wrist, solve() bends the fingers.
  const targets = [[250, 200], [350, 160]];
  const at = TactileHand.place(['thumb', 'index'], targets, { side: 'R', s: 300 });
  const tips = hand.set({
    ...at, s: 300, lift: 0,
    fingers: { thumb: { to: targets[0] }, index: { to: targets[1] }, middle: { c: 0.52 }, ring: { c: 0.48 }, little: { c: 0.46 } },
  });
  // tips.index -> [x, y] in the parent's units, for drawing a contact ring
</script>
```

`set(pose)` takes:

- `x` and `y`: the wrist, in the parent's units.
- `rot`: degrees. 0 means the fingers point up.
- `s`: hand length (wrist crease to the tip of the middle finger).
- `lift`: 0 when the hand touches, 1 when it hovers. Raising it moves the hand back along the arm, scales it up slightly, and spreads and softens the shadow.
- `opacity`.
- `fingers`: for each digit, either `{ to: [x, y] }` to reach a point (the curl is solved) or `{ c, a }`. `c` is the curl, from 0.2 (tucked) to 1.05 (flat). `a` is the digit's direction in radians from straight up, in the hand's own frame; negative turns it toward the thumb side. Left out, each digit keeps its rest angle.

`set()` returns every fingertip in the parent's units.

`place(names, targets, { side, s, rot?, c?, a? })` returns `{ x, y, rot }` for a wrist that lets those digits reach those targets. When `rot` is left out, it is worked out from the first two targets. To keep a moving hand from swinging its arm around, pass `rot` and let it change more slowly than the fingers do.

## The look

- Skin `#E8B796`, shading `#C98E6B`, a soft drop shadow that grows with `lift`.
- Contact rings and ripples are not part of the rig. The site draws them in the brand blue `#4ea1ff`, on the drawn pad and at the recorded coordinates on the QNX recording.
- The palm and forearm are one smooth outline, so there is no seam at the wrist. Fingers taper and have joint creases and a PIP knuckle highlight. Nails show only while a finger is mostly straight: seen from above, a curled finger hides its nail.

## How it was built

It follows the hand rules from the anidoodle skill (`hands.ts`):

- The knuckles sit on an arc. The middle knuckle is furthest out and the little finger's is well back.
- Finger lengths run middle > ring >= index > little.
- The thumb's metacarpal is buried in the thenar mass, so the visible thumb leaves the palm at its MCP joint.
- Nails sit on the back of the last phalanx.
- Segment lengths and widths are the Buchholz & Armstrong ratios that `hands.ts` uses, in units of hand length.

Curl is shown as foreshortening: from above, a finger bending toward the glass gets shorter, and its distal segments fold most. `{ to }` solves the curl by bisection so that the projected fingertip lands on the target.

No one was asked for these choices: a realistic hand rather than a cartoon one, the back of the hand rather than the palm, and blue contact rings rather than the per-finger colours of the fingerpaint app. To give each finger its own colour instead, colour each ring from the app's palette in the order the contacts were made (`#ff5a5f`, `#3ecf8e`, `#4ea1ff`, ...).
