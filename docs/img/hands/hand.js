/* Tactile hand rig: a human hand seen from above (the back of the hand, palm down), drawn in SVG.
 *
 * Built to anidoodle's hand rules (its hands.ts): the knuckles sit on an ARC with the middle
 * knuckle furthest out and the little finger's well back; finger lengths run middle > ring >= index
 * > little; the thumb's metacarpal is buried in the thenar mass, so the visible thumb leaves the
 * palm at its MCP joint; nails sit on the back of the last phalanx. Segment lengths and widths are
 * taken from hands.ts (Buchholz & Armstrong 1992 ratios), in units of hand length (wrist crease to
 * the tip of the middle finger).
 *
 * No dependencies. Usage:
 *   const hand = TactileHand.create(svgGroup, { side: 'R' });         // or 'L'
 *   hand.set({ x, y, rot, s, lift, fingers: { index: { to: [px, py] }, middle: { c: 0.6 } } });
 *   // x, y: wrist position in the parent's units; rot: degrees (0 = fingers up); s: hand length
 *   // in the parent's units; lift: 0 touching, 1 hovering; a finger takes { to: [x, y] } to reach
 *   // a point (its curl is solved) or { c, a } (curl 0.2..1.05, angle in radians from straight up).
 *   // set() returns the fingertip positions in the parent's units.
 *   TactileHand.place(['thumb', 'index'], [[x0, y0], [x1, y1]], { side, s, rot? }) -> { x, y, rot }
 */
(function (root) {
  'use strict';
  const NS = 'http://www.w3.org/2000/svg';
  const DEG = Math.PI / 180;
  // RIGHT hand, local units: origin at the wrist crease, fingers toward -y, thumb toward -x.
  const DIGITS = {
    thumb:  { mcp: [-0.214, -0.235], len: [0.165, 0.14],          w: 0.056, rest: -0.66, c: 0.9 },
    index:  { mcp: [-0.148, -0.448], len: [0.225, 0.14, 0.105],  w: 0.047, rest: -0.07, c: 0.62 },
    middle: { mcp: [-0.049, -0.472], len: [0.245, 0.16, 0.12],   w: 0.049, rest: -0.01, c: 0.58 },
    ring:   { mcp: [ 0.046, -0.456], len: [0.232, 0.152, 0.11],  w: 0.045, rest: 0.06, c: 0.55 },
    little: { mcp: [ 0.134, -0.414], len: [0.182, 0.112, 0.096], w: 0.039, rest: 0.15, c: 0.52 },
  };
  const ORDER = ['little', 'ring', 'middle', 'index'];   // back to front

  // Seen from above, a finger that curls toward the surface gets shorter: the distal segments
  // fold most. c = 1 is straight, c < 1 curled, up to 1.05 stretched flat.
  function factors(c, n) {
    const k = n === 2 ? [0.5, 1.3] : [0.35, 1.15, 1.5];
    return k.map((m) => Math.max(0.12, Math.min(1.06, 1 - (1 - c) * m)));
  }
  function reach(d, c) { return factors(c, d.len.length).reduce((a, f, i) => a + f * d.len[i], 0); }
  function solveCurl(d, dist) {               // bisection: the curl whose projected reach is dist
    let lo = 0.2, hi = 1.05;
    if (dist >= reach(d, hi)) return hi;
    if (dist <= reach(d, lo)) return lo;
    for (let i = 0; i < 24; i++) { const m = (lo + hi) / 2; if (reach(d, m) < dist) lo = m; else hi = m; }
    return (lo + hi) / 2;
  }
  const dir = (a) => [Math.sin(a), -Math.cos(a)];

  // local -> parent and back
  function toParent(p, pose, m) {
    const r = pose.rot * DEG, c = Math.cos(r), s = Math.sin(r), x = p[0] * m * pose.s, y = p[1] * pose.s;
    return [pose.x + x * c - y * s, pose.y + x * s + y * c];
  }
  function toLocal(p, pose, m) {
    const r = -pose.rot * DEG, c = Math.cos(r), s = Math.sin(r), x = p[0] - pose.x, y = p[1] - pose.y;
    return [(x * c - y * s) / pose.s * m, (x * s + y * c) / pose.s];
  }

  // Solve every digit: angle a, curl c, and where its tip lands (local and parent units).
  function solve(pose, side) {
    const m = side === 'L' ? -1 : 1, out = {};
    for (const name of Object.keys(DIGITS)) {
      const d = DIGITS[name], f = (pose.fingers && pose.fingers[name]) || {};
      let a = f.a != null ? f.a : d.rest, c = f.c != null ? f.c : d.c;
      if (f.to) {
        const t = toLocal(f.to, pose, m), dx = t[0] - d.mcp[0], dy = t[1] - d.mcp[1];
        a = Math.atan2(dx, -dy); c = solveCurl(d, Math.hypot(dx, dy));
      }
      const L = reach(d, c), v = dir(a), tip = [d.mcp[0] + v[0] * L, d.mcp[1] + v[1] * L];
      out[name] = { a, c, tip, at: toParent(tip, pose, m) };
    }
    return out;
  }

  // Where to put the wrist so the named fingers land on the targets with a natural curl.
  function place(names, targets, o) {
    const m = o.side === 'L' ? -1 : 1, s = o.s, c = o.c || 0.86;
    const loc = names.map((n) => { const d = DIGITS[n], L = reach(d, c), v = dir(o.a && o.a[n] != null ? o.a[n] : d.rest); return [(d.mcp[0] + v[0] * L) * m * s, (d.mcp[1] + v[1] * L) * s]; });
    let rot = o.rot;
    if (rot == null) {
      if (names.length < 2) rot = 0;
      else {
        const a = names.length - 1, tl = Math.atan2(targets[a][1] - targets[0][1], targets[a][0] - targets[0][0]);
        const ll = Math.atan2(loc[a][1] - loc[0][1], loc[a][0] - loc[0][0]);
        rot = (tl - ll) / DEG;
      }
    }
    const r = rot * DEG, cs = Math.cos(r), sn = Math.sin(r);
    let lx = 0, ly = 0, tx = 0, ty = 0;
    loc.forEach((p, i) => { lx += p[0] * cs - p[1] * sn; ly += p[0] * sn + p[1] * cs; tx += targets[i][0]; ty += targets[i][1]; });
    const n = names.length;
    return { x: tx / n - lx / n, y: ty / n - ly / n, rot };
  }

  // ---- drawing ----------------------------------------------------------------------------
  let uid = 0;
  const el = (tag, attrs, parent) => { const e = document.createElementNS(NS, tag); for (const k in attrs) e.setAttribute(k, attrs[k]); if (parent) parent.appendChild(e); return e; };
  const f3 = (v) => Math.round(v * 10000) / 10000;

  // A smooth closed outline through points (Catmull-Rom as cubic Beziers).
  function smooth(pts, closed) {
    const n = pts.length, P = (i) => pts[(i + n) % n];
    let d = `M${f3(pts[0][0])} ${f3(pts[0][1])}`;
    const last = closed ? n : n - 1;
    for (let i = 0; i < last; i++) {
      const p0 = closed || i > 0 ? P(i - 1) : P(i), p1 = P(i), p2 = P(i + 1), p3 = closed || i < n - 2 ? P(i + 2) : P(i + 1);
      d += ` C${f3(p1[0] + (p2[0] - p0[0]) / 6)} ${f3(p1[1] + (p2[1] - p0[1]) / 6)} ${f3(p2[0] - (p3[0] - p1[0]) / 6)} ${f3(p2[1] - (p3[1] - p1[1]) / 6)} ${f3(p2[0])} ${f3(p2[1])}`;
    }
    return d + (closed ? 'Z' : '');
  }

  // The outline of one digit in its own frame: base at 0,0, pointing to -y.
  function digitShape(d, c) {
    const fs = factors(c, d.len.length), segs = d.len.map((l, i) => l * fs[i]);
    const w = d.w, joints = [0], widths = d.len.length === 2 ? [1.12, 0.98, 0.9] : [1.0, 0.95, 0.88, 0.82];
    segs.forEach((s) => joints.push(joints[joints.length - 1] + s));
    const tipLen = joints[joints.length - 1], tw = w * widths[widths.length - 1];
    const left = [], right = [];
    joints.forEach((y, i) => {
      if (i === joints.length - 1) return;
      const ww = w * widths[i] * (i > 0 ? 1.04 : 1);         // a little fullness at each knuckle
      left.push([-ww, -y]); right.unshift([ww, -y]);
      if (i < joints.length - 2) { const mid = (y + joints[i + 1]) / 2, mw = w * (widths[i] + widths[i + 1]) / 2 * 0.97; left.push([-mw, -mid]); right.unshift([mw, -mid]); }
    });
    // the pad of the fingertip: a rounded end
    const yT = -tipLen, cap = [];
    for (let k = 0; k <= 6; k++) { const t = Math.PI * (1 - k / 6); cap.push([Math.cos(t) * tw, yT + tw * 0.9 - Math.sin(t) * tw]); }
    const lastL = [-tw * 1.02, yT + tw * 1.6], lastR = [tw * 1.02, yT + tw * 1.6];
    const pts = [[-w * 1.02, 0.05], ...left, lastL, ...cap, lastR, ...right, [w * 1.02, 0.05]];
    return { d: smooth(pts, true), joints, segs, tw, w };
  }

  function create(parent, opts) {
    opts = opts || {};
    const side = opts.side === 'L' ? 'L' : 'R', m = side === 'L' ? -1 : 1, id = 'th' + (++uid);
    const root = el('g', { class: 'tactile-hand' }, parent);
    const defs = el('defs', {}, root);
    // skin: #E8B796, shading #C98E6B, light from the upper left
    const lg = (gid, stops, x2, y2) => { const g = el('linearGradient', { id: gid, x1: 0, y1: 0, x2: x2 == null ? 1 : x2, y2: y2 || 0 }, defs); stops.forEach(([o, c, a]) => el('stop', { offset: o, 'stop-color': c, 'stop-opacity': a == null ? 1 : a }, g)); return `url(#${gid})`; };
    const across = side === 'R'
      ? [[0, '#c98e6b'], [0.22, '#e2ad8b'], [0.5, '#efc4a5'], [0.78, '#e0a988'], [1, '#bf8463']]
      : [[0, '#bf8463'], [0.22, '#e0a988'], [0.5, '#efc4a5'], [0.78, '#e2ad8b'], [1, '#c98e6b']];
    const fingerFill = lg(id + 'f', across);
    const armFill = lg(id + 'a', side === 'R' ? [[0, '#c48a69'], [0.25, '#e0ab8a'], [0.5, '#eabb9b'], [0.8, '#d9a181'], [1, '#bb7f5f']] : [[0, '#bb7f5f'], [0.2, '#d9a181'], [0.5, '#eabb9b'], [0.75, '#e0ab8a'], [1, '#c48a69']]);
    const pg = el('radialGradient', { id: id + 'p', cx: 0.44, cy: 0.42, r: 0.62 }, defs);
    [[0, '#f6d3b8', 0.75], [0.6, '#efc3a4', 0.35], [1, '#e8b796', 0]].forEach(([o, c, a]) => el('stop', { offset: o, 'stop-color': c, 'stop-opacity': a }, pg));
    const kg = el('radialGradient', { id: id + 'k' }, defs);
    [[0, '#f8d9c3', 0.9], [1, '#f8d9c3', 0]].forEach(([o, c, a]) => el('stop', { offset: o, 'stop-color': c, 'stop-opacity': a }, kg));
    const ng = lg(id + 'n', [[0, '#f6d6c6'], [0.5, '#efc3ad'], [1, '#e2ab93']], 0, 1);
    const shadowF = el('filter', { id: id + 's', x: '-30%', y: '-30%', width: '160%', height: '160%' }, defs);
    const drop = el('feDropShadow', { dx: 4, dy: 6, stdDeviation: 5, 'flood-color': '#000', 'flood-opacity': 0.45 }, shadowF);

    const outer = el('g', { filter: `url(#${id}s)` }, root);
    const body = el('g', {}, outer);
    const stroke = { stroke: '#a86f50', 'stroke-opacity': 0.55, 'stroke-width': 0.0045, 'stroke-linejoin': 'round' };

    // forearm and wrist, then the thumb (its root goes under the thenar mass; when it opposes it
    // passes under the hand, as it does seen from above), the fingers, and the back of the hand
    // over the finger roots.
    const digits = {};
    const makeDigit = (name) => {
      const g = el('g', {}, body), skin = el('path', { fill: fingerFill, ...stroke }, g);
      const crease = el('path', { fill: 'none', stroke: '#a86f50', 'stroke-opacity': 0.42, 'stroke-width': 0.0042, 'stroke-linecap': 'round' }, g);
      const knuckle = el('ellipse', { fill: `url(#${id}k)`, opacity: 0.55 }, g);
      const nail = el('path', { fill: ng, stroke: '#c98e74', 'stroke-opacity': 0.6, 'stroke-width': 0.003 }, g);
      const shine = el('path', { fill: '#fff', opacity: 0.35 }, g);
      digits[name] = { g, skin, crease, knuckle, nail, shine };
    };
    makeDigit('thumb');
    // the back of the hand and the forearm as one shape, so the wrist has no seam: thenar bulge
    // on the thumb side, the web to the index, the knuckle arc, the ulnar edge, the wrist, the arm
    const backPts = [[-0.205, 1.5], [-0.19, 0.8], [-0.158, 0.3], [-0.138, 0.06], [-0.165, -0.05], [-0.21, -0.15],
      [-0.236, -0.232], [-0.218, -0.3], [-0.19, -0.39], [-0.163, -0.462], [-0.1, -0.49], [-0.049, -0.506], [0.0, -0.501],
      [0.046, -0.49], [0.095, -0.469], [0.14, -0.442], [0.174, -0.402], [0.188, -0.32], [0.178, -0.2], [0.16, -0.08],
      [0.145, 0.02], [0.152, 0.07], [0.15, 0.3], [0.18, 0.8], [0.2, 1.5]];
    ORDER.forEach(makeDigit);
    el('path', { d: smooth(backPts, true), fill: armFill, ...stroke }, body);
    el('ellipse', { cx: -0.02, cy: -0.27, rx: 0.17, ry: 0.22, fill: `url(#${id}p)` }, body);
    // extensor tendons fanning from the wrist to the knuckles, faint
    const tendons = el('path', { fill: 'none', stroke: '#f6d2b9', 'stroke-opacity': 0.16, 'stroke-width': 0.01, 'stroke-linecap': 'round' }, body);
    tendons.setAttribute('d', ['index', 'middle', 'ring', 'little'].map((n) => { const p = DIGITS[n].mcp; return `M${f3(p[0] * 0.25)} -0.06 Q${f3(p[0] * 0.75)} ${f3(p[1] * 0.5)} ${f3(p[0])} ${f3(p[1] + 0.05)}`; }).join(' '));
    const knuckles = ['index', 'middle', 'ring', 'little'].map((n) => { const p = DIGITS[n].mcp; return el('ellipse', { cx: p[0], cy: p[1] - 0.006, rx: DIGITS[n].w * 0.95, ry: DIGITS[n].w * 0.7, fill: `url(#${id}k)`, opacity: 0.7 }, body); });
    // the crease where the thumb's web meets the back of the hand
    el('path', { d: 'M-0.205 -0.3 Q-0.178 -0.33 -0.172 -0.37', fill: 'none', stroke: '#a86f50', 'stroke-opacity': 0.35, 'stroke-width': 0.004, 'stroke-linecap': 'round' }, body);

    function drawDigit(name, s) {
      const d = DIGITS[name], v = digits[name], sh = digitShape(d, s.c);
      const deg = s.a / DEG;
      v.g.setAttribute('transform', `translate(${f3(d.mcp[0])} ${f3(d.mcp[1])}) rotate(${f3(deg)})`);
      v.skin.setAttribute('d', sh.d);
      // creases across the back of each finger joint; deeper when the joint is bent
      let cr = '';
      for (let i = 1; i < sh.joints.length - 1; i++) {
        const y = -sh.joints[i], ww = d.w * 0.55, bow = 0.006 + (1 - s.c) * 0.01;
        cr += `M${f3(-ww)} ${f3(y + 0.004)} Q0 ${f3(y - bow)} ${f3(ww)} ${f3(y + 0.004)} `;
        cr += `M${f3(-ww * 0.7)} ${f3(y + 0.013)} Q0 ${f3(y + 0.013 - bow * 0.6)} ${f3(ww * 0.7)} ${f3(y + 0.013)} `;
      }
      v.crease.setAttribute('d', cr);
      v.crease.setAttribute('stroke-opacity', f3(0.3 + (1 - s.c) * 0.35));
      v.knuckle.setAttribute('cx', 0); v.knuckle.setAttribute('cy', f3(-sh.joints[1] - 0.004));
      v.knuckle.setAttribute('rx', f3(d.w * 0.75)); v.knuckle.setAttribute('ry', f3(d.w * 0.5));
      // the nail on the back of the last phalanx, shorter as the finger curls toward the surface
      const tipY = -sh.joints[sh.joints.length - 1], last = sh.segs[sh.segs.length - 1];
      const nl = Math.max(0.012, last * 0.6), nw = sh.tw * 0.72, y0 = tipY + sh.tw * 0.55, y1 = y0 + nl;
      v.nail.setAttribute('d', `M${f3(-nw)} ${f3(y1)} L${f3(-nw)} ${f3(y0 + nw * 0.7)} Q${f3(-nw)} ${f3(y0 - nw * 0.25)} 0 ${f3(y0 - nw * 0.25)} Q${f3(nw)} ${f3(y0 - nw * 0.25)} ${f3(nw)} ${f3(y0 + nw * 0.7)} L${f3(nw)} ${f3(y1)} Q0 ${f3(y1 + nw * 0.35)} ${f3(-nw)} ${f3(y1)}Z`);
      const show = name === 'thumb' ? 1 : Math.max(0, Math.min(1, (s.c - 0.6) / 0.18));
      v.nail.setAttribute('opacity', f3(show)); v.shine.setAttribute('opacity', f3(show * 0.35));
      v.knuckle.setAttribute('opacity', f3(0.45 + (1 - show) * 0.4));
      v.shine.setAttribute('d', `M${f3(-nw * 0.55)} ${f3(y0 + nw * 0.5)} Q${f3(-nw * 0.45)} ${f3(y0)} ${f3(-nw * 0.05)} ${f3(y0 - nw * 0.05)} Q${f3(-nw * 0.3)} ${f3(y0 + nw * 0.3)} ${f3(-nw * 0.3)} ${f3(y1 - nw * 0.2)}Z`);
    }

    function set(pose) {
      const lift = Math.max(0, Math.min(1, pose.lift || 0));
      const sol = solve(pose, side);
      for (const n of Object.keys(DIGITS)) drawDigit(n, sol[n]);
      // lifting: the hand rises toward the viewer (a little larger, drawn back along the forearm)
      // and its shadow falls further away and softer
      const back = lift * 0.1, r = pose.rot * DEG;
      const ox = pose.x - Math.sin(r) * -back * pose.s, oy = pose.y + Math.cos(r) * back * pose.s, sc = pose.s * (1 + lift * 0.06);
      body.setAttribute('transform', `translate(${f3(ox)} ${f3(oy)}) rotate(${f3(pose.rot)}) scale(${f3(sc * m)} ${f3(sc)})`);
      const k = pose.s / 300;
      drop.setAttribute('dx', f3((3 + lift * 26) * k)); drop.setAttribute('dy', f3((5 + lift * 34) * k));
      drop.setAttribute('stdDeviation', f3((3.5 + lift * 13) * k));
      drop.setAttribute('flood-opacity', f3(0.5 - lift * 0.22));
      root.style.opacity = pose.opacity == null ? '' : pose.opacity;
      const tips = {};
      for (const n of Object.keys(sol)) tips[n] = sol[n].at;
      return tips;
    }
    return { set, el: root, side };
  }

  const api = { create, place, solve, DIGITS };
  if (typeof module === 'object' && module.exports) module.exports = api; else root.TactileHand = api;
})(typeof window !== 'undefined' ? window : globalThis);
