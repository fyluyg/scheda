//********************************************************************
// scheda designer: canvas rendering, hit-testing, selection and
// drag/resize interaction (served at /js/canvas.js).
//
// Everything here works in page space (pt); pt2px/px2pt convert
// to/from screen pixels via the global `zoom` (defined in app.js).
// Loaded after app.js and before palette.js/panels.js.
//********************************************************************
'use strict';
/* ─── snap grid + rulers + guides ───────────────────────────────── */
let rulerMark = { x: -1, y: -1 };  // pointer position while dragging (pt)
let guides = [];                   // [{o:'h'|'v', p: pt}] persisted locally
let guideDrag = null;              // {o, p, orig, idx} active guide drag
try {
  guides = JSON.parse(localStorage.getItem('scheda:guides') || '[]')
    .filter((g) => g && (g.o === 'h' || g.o === 'v') && typeof g.p === 'number');
} catch (e) { guides = []; }

const GUIDE_H = '#f59e0b', GUIDE_V = '#0ea5e9'; // horizontal/vertical colors
const GUIDE_GRAB = 4;  // snap distance to a guide (pt)

function saveGuides() {
  try { localStorage.setItem('scheda:guides', JSON.stringify(guides)); }
  catch (e) { /* storage unavailable: guides stay session-only */ }
}

/* Snap a page-space coordinate to the nearest guide within 4pt. */
function snapGuides(v) {
  let best = v, bd = GUIDE_GRAB;
  for (const g of guides) {
    const d = Math.abs(g.p - v);
    if (d < bd) { bd = d; best = g.p; }
  }
  return best;
}

/* Draw the page rulers (top + left) into the 18px canvas strips next to
   the page. Rebuilt by buildCanvas, so zoom/page-size changes follow;
   the blue marker tracks the pointer during a drag. */
function drawRulers(W, H) {
  const top = $('rulerTop'), left = $('rulerLeft');
  if (!top || !left) return;
  const pxW = Math.max(1, Math.round(pt2px(W)));
  const pxH = Math.max(1, Math.round(pt2px(H)));
  top.width = pxW; top.height = 18;
  left.width = 18; left.height = pxH;
  const tctx = top.getContext('2d', { willReadFrequently: true }),
    lctx = left.getContext('2d', { willReadFrequently: true });
  const minor = zoom * 5 >= 3;   // hide 5pt ticks when they crowd
  const labels = zoom * 10 >= 9; // hide 10pt numbers when they crowd
  tctx.clearRect(0, 0, top.width, 18);
  lctx.clearRect(0, 0, 18, left.height);
  tctx.strokeStyle = '#8b95a3'; lctx.strokeStyle = '#8b95a3';
  tctx.fillStyle = '#5b6470'; lctx.fillStyle = '#5b6470';
  tctx.font = '9px sans-serif'; lctx.font = '9px sans-serif';
  for (let x = 0; x <= W; x += 5) {
    const px = pt2px(x) + 0.5;
    if (x % 10 === 0) {
      tctx.beginPath(); tctx.moveTo(px, 6); tctx.lineTo(px, 18); tctx.stroke();
      if (labels) tctx.fillText(String(x), px + 2, 11);
    } else if (minor) {
      tctx.beginPath(); tctx.moveTo(px, 12); tctx.lineTo(px, 18); tctx.stroke();
    }
  }
  for (let y = 0; y <= H; y += 5) {
    const py = pt2px(y) + 0.5;
    if (y % 10 === 0) {
      lctx.beginPath(); lctx.moveTo(6, py); lctx.lineTo(18, py); lctx.stroke();
      if (labels) lctx.fillText(String(y), 2, py + 3);
    } else if (minor) {
      lctx.beginPath(); lctx.moveTo(12, py); lctx.lineTo(18, py); lctx.stroke();
    }
  }
  /* guide markers: a colored tab at the guide position on each ruler */
  for (const g of guides) {
    if (g.o === 'v' && g.p >= 0 && g.p <= W) {
      tctx.fillStyle = GUIDE_V;
      tctx.fillRect(pt2px(g.p) - 3, 0, 6, 18);
    }
    if (g.o === 'h' && g.p >= 0 && g.p <= H) {
      lctx.fillStyle = GUIDE_H;
      lctx.fillRect(0, pt2px(g.p) - 3, 18, 6);
    }
  }
  if (rulerMark.x >= 0) {
    const mx = pt2px(rulerMark.x), my = pt2px(rulerMark.y);
    tctx.fillStyle = '#2563eb';
    tctx.beginPath(); tctx.moveTo(mx - 4, 1); tctx.lineTo(mx + 4, 1);
    tctx.lineTo(mx, 7); tctx.closePath(); tctx.fill();
    lctx.fillStyle = '#2563eb';
    lctx.beginPath(); lctx.moveTo(1, my - 4); lctx.lineTo(1, my + 4);
    lctx.lineTo(7, my); lctx.closePath(); lctx.fill();
  }
}
/* ─── svg helpers ────────────────────────────────────────────────── */
const HANDLES = ['nw', 'n', 'ne', 'e', 'se', 's', 'sw', 'w'];
const svgNS = 'http://www.w3.org/2000/svg';
function el(name, attrs) {
  const e = document.createElementNS(svgNS, name);
  for (const k in attrs) e.setAttribute(k, attrs[k]);
  return e;
}
function rectEl(x, y, w, h, attrs) {
  const r = el('rect', {
    x: x, y: y, width: w, height: h,
    fill: 'transparent', stroke: 'transparent', ...attrs
  });
  return r;
}

/* Screen (px) helpers. The SVG viewBox is page-space (pt). */
function pt2px(v) { return v * zoom; }
function px2pt(v) { return v / zoom; }

/* Cached canvas bounding box. Reading getBoundingClientRect() on every
   pointer event forces a layout pass; the box only moves when the canvas
   scrolls, the window resizes or a splitter/zoom changes it, so those are
   the invalidation points (plus a 250 ms safety refresh). */
let canvasBox = null;
let canvasBoxAt = 0;
function invalidateCanvasBox() { canvasBox = null; }
function canvasRect() {
  const now = Date.now();
  if (canvasBox === null || now - canvasBoxAt > 250) {
    canvasBox = $('canvas').getBoundingClientRect();
    canvasBoxAt = now;
  }
  return canvasBox;
}
window.addEventListener('scroll', invalidateCanvasBox, true);
window.addEventListener('resize', invalidateCanvasBox);

/* Deepest band containing the page-space point, or null. */
function bandAtPoint(px, py) {
  let found = null;
  const walk = (bands, prefix) => {
    bands.forEach((b, i) => {
      const p = prefix + '[' + i + ']';
      const br = bandScreenRectOf(p);
      if (br && px >= br.x && px <= br.x + br.w &&
        py >= br.y && py <= br.y + br.h)
        found = p;
      walk(b.bands || [], p + '.bands');
    });
  };
  walk(model.page.bands, 'page.bands');
  return found;
}

/* Absolute screen rect of the band addressed by `bandPath`. Band
   geometry.y is the accumulated offset inside its own container, so
   nested bands add their parent rect on the way down (F1). */
function bandScreenRectOf(bandPath) {
  const m = /^page\.bands\[(\d+)\]/.exec(bandPath);
  if (!m) return null;
  let cur = model.page.bands[+m[1]];
  if (!cur) return null;
  let x = model.page.marginLeft + cur.geometry[0];
  let y = model.page.marginTop + cur.geometry[1];
  let rest = bandPath.slice(m[0].length);
  while (rest.length) {
    const mm = /^\.bands\[(\d+)\]/.exec(rest);
    if (!mm) return null;
    cur = cur.bands[+mm[1]];
    if (!cur) return null;
    x += cur.geometry[0];
    y += cur.geometry[1];
    rest = rest.slice(mm[0].length);
  }
  return { x: x, y: y, w: cur.geometry[2], h: cur.geometry[3] };
}

/* Absolute screen rect of the item addressed by `path`. */
function itemScreenRect(path) {
  const r = resolve(path);
  if (!r) return null;
  const b = bandScreenRectOf(path.replace(/\.items\[\d+\]$/, ''));
  if (!b) return null;
  const g = r.obj.geometry;
  return { x: b.x + g[0], y: b.y + g[1], w: g[2], h: g[3] };
}

/* The array holding the bands of the container path ("page.bands" or a
   nested ".bands" container), or null. */
function bandArrayAt(contPath) {
  if (contPath === 'page.bands') return model.page.bands;
  const m = /^page\.bands\[(\d+)\]/.exec(contPath);
  if (!m) return null;
  let cur = model.page.bands[+m[1]];
  if (!cur) return null;
  let rest = contPath.slice(m[0].length);
  if (rest === '.bands') return cur.bands;
  while (rest.length) {
    const mm = /^\.bands\[(\d+)\]/.exec(rest);
    if (!mm) return null;
    cur = cur.bands[+mm[1]];
    if (!cur) return null;
    rest = rest.slice(mm[0].length);
  }
  return cur.bands;
}

let drag = null;        // item move/resize/band-height drag
let dragLast = null;    // latest pointer sample, applied on the next frame
let dragPending = false; // a drag rebuild is already queued in rAF
let bandDrag = null;    // band reorder drag (candidate until threshold)
let dropBandPath = null; // band highlighted as the drop target (F2)

function buildCanvas() {
  const svg = $('canvas');
  const W = PAGE_W(), H = PAGE_H();
  svg.setAttribute('width', pt2px(W));
  svg.setAttribute('height', pt2px(H));
  svg.setAttribute('viewBox', '0 0 ' + W + ' ' + H);
  svg.innerHTML = '';
  drawRulers(W, H);

  /* grid dots (10pt pitch) - decorative, never capture pointer.
     One tiled <pattern> + a single rect instead of one <circle> per dot:
     an A4 page is ~5000 dots, and rebuilding that many SVG nodes on every
     animation frame is what made dragging stutter. */
  const defs = el('defs', {});
  const pat = el('pattern', {
    id: 'scagrid', width: 10, height: 10,
    patternUnits: 'userSpaceOnUse', patternTransform: 'translate(5,5)'
  });
  pat.appendChild(el('circle', { cx: 5, cy: 5, r: 0.7, fill: '#eef0f3' }));
  defs.appendChild(pat);
  svg.appendChild(defs);
  const grid = rectEl(0, 0, W, H, { fill: 'url(#scagrid)' });
  grid.setAttribute('pointer-events', 'none');
  svg.appendChild(grid);
  /* drag guide lines: crosshair through the pointer while dragging */
  if (rulerMark.x >= 0) {
    for (const [a, b, c, d] of [
      [rulerMark.x, 0, rulerMark.x, H], [0, rulerMark.y, W, rulerMark.y]
    ]) {
      const l = el('line', {
        x1: a, y1: b, x2: c, y2: d, stroke: '#2563eb',
        'stroke-width': 0.6, 'stroke-dasharray': '3,3'
      });
      l.setAttribute('pointer-events', 'none');
      svg.appendChild(l);
    }
  }
  /* margins */
  const ml = model.page.marginLeft, mt = model.page.marginTop,
    mr = model.page.marginRight, mb = model.page.marginBottom;
  const mg = rectEl(ml, mt, W - ml - mr, H - mt - mb,
    { fill: 'none', stroke: '#f0a0a0', 'stroke-dasharray': '4,3', 'stroke-width': 0.8 });
  mg.setAttribute('pointer-events', 'none');
  svg.appendChild(mg);

  /* bands + items */
  const bandsLayer = el('g', {});
  svg.appendChild(bandsLayer);
  const drawItems = (bands, prefix) => {
    bands.forEach((b, i) => {
      const bandPath = prefix + '[' + i + ']';
      const br = bandScreenRectOf(bandPath);
      const selected = selection === bandPath;
      const bg = rectEl(br.x, br.y, br.w, br.h, {
        fill: b.type === 'Data' ? '#f6fbff' : '#fcfdfe',
        stroke: selected ? '#2563eb' : '#9aa5b1',
        'stroke-width': selected ? 1.6 : 0.7,
        'stroke-dasharray': selected ? 'none' : '4,3'
      });
      if (bandPath === dropBandPath) bg.classList.add('drop-target');
      bg.style.cursor = placeKind ? 'crosshair' : 'pointer';
      bg.addEventListener('pointerdown', (e) => {
        if (placeKind) { placeInBand(bandPath, e); e.stopPropagation(); return; }
        select(bandPath);
        // Band background: a candidate reorder drag (becomes a real drag
        // past the 3pt threshold, otherwise it was a plain click/select).
        startBandDrag(e, bandPath);
        e.stopPropagation();
      });
      bandsLayer.appendChild(bg);
      const lab = el('text', {
        x: br.x + 4, y: br.y + 11, 'font-size': 9,
        fill: '#6b7280'
      });
      lab.textContent = b.type;
      bandsLayer.appendChild(lab);
      (b.items || []).forEach((it, j) => {
        const ip = bandPath + '.items[' + j + ']';
        drawItem(ip, bandsLayer);
      });
      /* band height handle */
      const hh = handle(br.x + br.w / 2, br.y + br.h, bandPath, 'band-h');
      bandsLayer.appendChild(hh);
      drawItems(b.bands || [], bandPath + '.bands');
    });
  };
  drawItems(model.page.bands, 'page.bands');

  /* band reorder drag: translucent overlay follows the pointer, an
     insertion line marks the target gap. */
  if (bandDrag && bandDrag.active) {
    const fr = bandDrag.rect;
    const ov = rectEl(fr.x, fr.y + bandDrag.dy, fr.w, fr.h, {
      fill: '#2563eb', 'fill-opacity': 0.12,
      stroke: '#2563eb', 'stroke-width': 1.2
    });
    ov.setAttribute('pointer-events', 'none');
    svg.appendChild(ov);
    if (bandDrag.insY !== null) {
      const il = el('line', {
        x1: fr.x, y1: bandDrag.insY,
        x2: fr.x + fr.w, y2: bandDrag.insY,
        stroke: '#f59e0b', 'stroke-width': 2, 'stroke-dasharray': '6,3'
      });
      il.setAttribute('pointer-events', 'none');
      svg.appendChild(il);
    }
  }

  /* page outline */
  const outline = rectEl(0, 0, W, H, { fill: 'none', stroke: '#c3cbd4', 'stroke-width': 0.6 });
  outline.setAttribute('pointer-events', 'none');
  svg.appendChild(outline);

  /* Re-attach the placement ghost: the redraw above wiped the element,
     so rebuild it from the last known slot. */
  if (placeKind && ghost) {
    const br = bandScreenRectOf(ghost.bandPath);
    if (br) {
      const d = ITEM_DEFS[ghost.kind] || [120, 30];
      const g = el('rect', {
        id: 'ghost', x: br.x + ghost.x,
        y: br.y + ghost.y, width: d[0], height: d[1]
      });
      svg.appendChild(g);
    }
  }

  /* User guides: rendered LAST so they stay on top of bands, items,
     overlays and the ghost. Each guide is a visible line plus a wider
     invisible hit line (dragging a guide is grabbing the line itself;
     delete by dragging it back onto its ruler). Drawing on top is what
     makes the hit line reachable across bands/items (later SVG siblings
     win pointer events). */
  guides.forEach((g, gi) => {
    if (g.p < 0 || g.p > (g.o === 'h' ? H : W)) return;
    const horiz = g.o === 'h';
    const vis = el('line', horiz
      ? { x1: 0, y1: g.p, x2: W, y2: g.p, stroke: GUIDE_H, 'stroke-width': 0.7 }
      : { x1: g.p, y1: 0, x2: g.p, y2: H, stroke: GUIDE_V, 'stroke-width': 0.7 });
    vis.setAttribute('pointer-events', 'none');
    svg.appendChild(vis);
    const hit = el('line', horiz
      ? { x1: 0, y1: g.p, x2: W, y2: g.p }
      : { x1: g.p, y1: 0, x2: g.p, y2: H });
    hit.setAttribute('stroke', 'transparent');
    hit.setAttribute('stroke-width', String(7 / zoom));
    hit.setAttribute('pointer-events', 'stroke');
    hit.style.cursor = horiz ? 'ns-resize' : 'ew-resize';
    hit.addEventListener('pointerdown', (e) => {
      startGuideDrag(e, gi);
      e.stopPropagation();
    });
    svg.appendChild(hit);
  });

  /* Deselect when the empty page area is clicked. Using pointerdown keeps
     the selection set by a band/item handler (its pointerdown stops
     propagation) from being reverted by the later click event. In place
     mode, clicks that reach here (band labels, margins, grid) target the
     band under the pointer instead. */
  svg.onpointerdown = (e) => {
    if (placeKind) {
      const rect = canvasRect();
      const bp = bandAtPoint(px2pt(e.clientX - rect.left),
        px2pt(e.clientY - rect.top));
      if (bp) placeInBand(bp, e);
      else setStatus('Click inside a band to place the item', true);
      return;
    }
    if (e.target === svg) select('page');
  };
}

function drawItem(path, layer) {
  const r = resolve(path);
  if (!r) return;
  const it = r.obj;
  const rc = itemScreenRect(path);
  if (!rc) return;
  const selected = selection === path || selectedSet.has(path);
  const main = selection === path;
  const g = el('g', {});
  // Rotation: turn the whole group (background, content, resize handles)
  // around the item box centre, mirroring the render backends.
  const ang = parseFloat(getProp(it, 'angle')) || 0;
  if (ang !== 0) {
    g.setAttribute('transform', 'rotate(' + ang + ' ' +
      (rc.x + rc.w / 2) + ' ' + (rc.y + rc.h / 2) + ')');
  }
  if (it.kind === 'Text') {
    const t = sampleText(getProp(it, 'content') || '');
    const bg = rectEl(rc.x, rc.y, rc.w, rc.h, {
      fill: selected ? '#dbe7ff' : '#eef4ff',
      stroke: selected ? '#2563eb' : '#7ea2e4', 'stroke-width': selected ? 1.6 : 0.8
    });
    g.appendChild(bg);
    // WYSIWYG: mirror the engine's Text rendering. The font sugar
    // properties (fontFamily/fontSize/bold/italic/underline) and the
    // foreground/halign/valign props drive the same visual attributes
    // here (the viewBox is page space, so font-size is in pt), making
    // property-panel edits visible on the canvas immediately.
    const f = it.font || {};
    const size = Math.max(1, f.size || 10);
    const halign = getProp(it, 'halign') || 'left';
    const valign = getProp(it, 'valign') || 'top';
    const txAttrs = {
      x: halign === 'hcenter' ? rc.x + rc.w / 2 :
        (halign === 'right' ? rc.x + rc.w - 3 : rc.x + 3),
      y: valign === 'vcenter' ? rc.y + rc.h / 2 + size * 0.35 :
        (valign === 'bottom' ? rc.y + rc.h - size * 0.25 :
          rc.y + size * 0.8),
      'font-size': size,
      'font-weight': f.bold ? 'bold' : 'normal',
      'font-style': f.italic ? 'italic' : 'normal',
      'text-decoration': f.underline ? 'underline' : 'none',
      fill: getProp(it, 'foreground') || '#1f2937'
    };
    if (f.family) txAttrs['font-family'] = f.family;
    if (halign === 'hcenter' || halign === 'right')
      txAttrs['text-anchor'] = halign === 'hcenter' ? 'middle' : 'end';
    const tx = el('text', txAttrs);
    tx.textContent = t.slice(0, 40) || 'Text';
    g.appendChild(tx);
  } else if (it.kind === 'Shape') {
    const sh = getProp(it, 'shape') || 'rectangle';
    let s;
    if (sh === 'horizontalLine' || sh === 'verticalLine') {
      s = el('line', {
        x1: rc.x, y1: rc.y + rc.h / 2, x2: rc.x + rc.w, y2: rc.y + rc.h / 2,
        stroke: selected ? '#2563eb' : '#64748b', 'stroke-width': 1.4
      });
    } else if (sh === 'ellipse') {
      s = el('ellipse', {
        cx: rc.x + rc.w / 2, cy: rc.y + rc.h / 2, rx: rc.w / 2, ry: rc.h / 2,
        fill: selected ? '#dbe7ff' : '#eef4ff', stroke: selected ? '#2563eb' : '#7ea2e4',
        'stroke-width': 0.9
      });
    } else {
      s = rectEl(rc.x, rc.y, rc.w, rc.h, {
        fill: selected ? '#dbe7ff' : '#eef4ff',
        stroke: selected ? '#2563eb' : '#7ea2e4', 'stroke-width': 0.9
      });
    }
    g.appendChild(s);
  } else {
    const icons = {
      Image: '▧', Chart: '📊', Barcode: '▮▮▯', SubReport: '▤',
      Table: '▦'
    };
    const bg = rectEl(rc.x, rc.y, rc.w, rc.h, {
      fill: selected ? '#dbe7ff' : '#f6f8fa',
      stroke: selected ? '#2563eb' : '#94a3b8', 'stroke-width': 0.9
    });
    g.appendChild(bg);
    const tx = el('text', {
      x: rc.x + 3, y: rc.y + rc.h / 2 + 3.5, 'font-size': 9,
      fill: selected ? '#1d4ed8' : '#475569'
    });
    // Alias authoring tags stay visible as the tag the
    // plugin registered, matching what the XML/HTML export will emit.
    tx.textContent = (icons[it.kind] || '\u25A3') + ' ' + (it.upgrade || it.kind);
    g.appendChild(tx);
  }
  g.style.cursor = 'move';
  g.addEventListener('pointerdown', (e) => {
    select(path, e.shiftKey);
    startDrag(e, 'move', path);
    e.stopPropagation();
  });
  layer.appendChild(g);

  if (main) {
    for (const h of HANDLES) {
      const hc = handleAt(rc, h);
      // Handles live inside the (possibly rotated) group so they follow
      // the item's visual frame.
      g.appendChild(handle(hc.x, hc.y, path, h));
    }
  }
}

function handle(cx, cy, path, h) {
  const c = el('circle', {
    cx: cx, cy: cy, r: Math.max(3.5, 4.5 / zoom),
    fill: '#fff', stroke: '#2563eb', 'stroke-width': 1.2
  });
  c.style.cursor = h === 'band-h' ? 'ns-resize' : 'nwse-resize';
  c.addEventListener('pointerdown', (e) => {
    select(path);
    startDrag(e, h === 'band-h' ? 'band-h' : 'resize', path, h);
    e.stopPropagation();
  });
  return c;
}
function handleAt(rc, h) {
  const xs = {
    nw: rc.x, n: rc.x + rc.w / 2, ne: rc.x + rc.w,
    e: rc.x + rc.w, se: rc.x + rc.w, s: rc.x + rc.w / 2,
    sw: rc.x, w: rc.x
  };
  const ys = {
    nw: rc.y, n: rc.y, ne: rc.y, e: rc.y + rc.h / 2,
    se: rc.y + rc.h, s: rc.y + rc.h, sw: rc.y + rc.h,
    w: rc.y + rc.h / 2
  };
  return { x: xs[h], y: ys[h] };
}

function startDrag(e, m, path, h) {
  const svg = $('canvas');
  const r = canvasRect();
  drag = {
    mode: m, path: path, handle: h,
    sx: px2pt(e.clientX - r.left), sy: px2pt(e.clientY - r.top)
  };
  dragLast = null;
  dragPending = false;
  const res = resolve(path);
  if (!res) return;
  const g = res.obj.geometry;
  drag.ox = g[0]; drag.oy = g[1]; drag.ow = g[2]; drag.oh = g[3];
  // The owning band's absolute rect anchors the move drag (F4).
  drag.bandRect = bandScreenRectOf(path.replace(/\.items\[\d+\]$/, '')) ||
    { x: 0, y: 0, w: 0, h: 0 };
  // Listen on window: the live redraw rebuilds the SVG, which would
  // otherwise drop handlers bound to the (old) svg element.
  window.addEventListener('pointermove', dragMove);
  window.addEventListener('pointerup', dragEnd);
  e.preventDefault();
}
function snap(v, e) {
  // Snap to the 5pt grid unless Alt is held: Alt inverts the toolbar
  // toggle (XOR) so either state offers fine placement on demand.
  // e is optional: callers without a pointer event (palette placement)
  // always snap.
  e = e || {};
  return (snapOn !== !!e.altKey) ? Math.round(v / GRID) * GRID : v;
}
/* ─── guides: create from rulers, drag, delete ─────────────────── */
/* Pull a new guide out of a ruler; `o` is its orientation. The guide is
   pushed immediately and follows the pointer until released over the page
   (releasing on the ruler cancels the creation). */
function startGuideCreate(e, o) {
  const svg = $('canvas');
  const r = canvasRect();
  const p = o === 'h'
    ? Math.min(Math.max(0, px2pt(e.clientY - r.top)), PAGE_H())
    : Math.min(Math.max(0, px2pt(e.clientX - r.left)), PAGE_W());
  guides.push({ o: o, p: p });
  guideDrag = { o: o, idx: guides.length - 1, orig: p, created: true };
  guideLast = null;
  guidePending = false;
  window.addEventListener('pointermove', guideDragMove);
  window.addEventListener('pointerup', guideDragEnd);
  setStatus(o === 'h' ? 'Horizontal guide — drag back to the left ruler to delete'
    : 'Vertical guide — drag back to the top ruler to delete');
  buildCanvas();
  e.preventDefault();
}
/* Drag an existing guide (the hit line calls this with its index). */
function startGuideDrag(e, idx) {
  guideDrag = {
    o: guides[idx].o, idx: idx, orig: guides[idx].p,
    created: false
  };
  guideLast = null;
  guidePending = false;
  window.addEventListener('pointermove', guideDragMove);
  window.addEventListener('pointerup', guideDragEnd);
  e.preventDefault();
}
let guideLast = null;
let guidePending = false;
function guideDragMove(e) {
  if (!guideDrag) return;
  guideLast = { x: e.clientX, y: e.clientY };
  if (guidePending) return;
  guidePending = true;
  requestAnimationFrame(() => {
    guidePending = false;
    if (guideDrag === null || guideLast === null) return;
    guideFrame(guideLast);
  });
}
function guideFrame(p) {
  const r = canvasRect();
  const nx = px2pt(p.x - r.left), ny = px2pt(p.y - r.top);
  rulerMark = { x: nx, y: ny };
  const pt = guideDrag.o === 'h' ? ny : nx;
  guides[guideDrag.idx].p = Math.min(Math.max(0, pt),
    guideDrag.o === 'h' ? PAGE_H() : PAGE_W());
  buildCanvas();
}
function guideDragEnd(e) {
  window.removeEventListener('pointermove', guideDragMove);
  window.removeEventListener('pointerup', guideDragEnd);
  rulerMark = { x: -1, y: -1 };
  if (!guideDrag) return;
  if (guideLast) guideFrame(guideLast); // land the final pointer sample
  guideLast = null;
  const d = guideDrag;
  guideDrag = null;
  // Released on the ruler strip: cancel the creation or delete the guide.
  const tr = $('rulerTop').getBoundingClientRect();
  const lr = $('rulerLeft').getBoundingClientRect();
  const overRuler = (d.o === 'h' && e.clientX <= lr.right + 2) ||
    (d.o === 'v' && e.clientY <= tr.bottom + 2);
  if (overRuler) {
    guides.splice(d.idx, 1);
    saveGuides();
    setStatus('Guide deleted');
  } else {
    saveGuides();
    setStatus('');
  }
  buildCanvas();
}
/* Escape while dragging a guide: a fresh guide disappears, a moved one
   springs back to its previous position. */
function cancelGuideDrag() {
  if (!guideDrag) return;
  const d = guideDrag;
  guideDrag = null;
  window.removeEventListener('pointermove', guideDragMove);
  window.removeEventListener('pointerup', guideDragEnd);
  if (d.created) {
    guides.splice(d.idx, 1);
    setStatus('');
  } else {
    guides[d.idx].p = d.orig;
    setStatus('');
  }
  rulerMark = { x: -1, y: -1 };
  buildCanvas();
}
function dragMove(e) {
  if (!drag) return;
  // Throttle to one rebuild per animation frame: a 120 Hz+ mouse fires
  // several pointermove events per frame, and each one used to re-read the
  // canvas rect (forcing layout) and rebuild the whole SVG.
  dragLast = { x: e.clientX, y: e.clientY, altKey: e.altKey };
  if (dragPending) return;
  dragPending = true;
  requestAnimationFrame(() => {
    dragPending = false;
    if (drag === null || dragLast === null) return;
    dragFrame(dragLast);
  });
}
function dragFrame(e) {
  const r = canvasRect();
  const mx = px2pt(e.x - r.left), my = px2pt(e.y - r.top);
  const dx = mx - drag.sx, dy = my - drag.sy;
  rulerMark = { x: mx, y: my };
  if (drag.mode === 'band-h') {
    // The band's bottom edge snaps to the grid, then to guides.
    let h = Math.max(8, snap(drag.oh + dy, e));
    h = Math.max(8, snapGuides(drag.oy + h) - drag.oy);
    setGeometryLive(drag.path, drag.ox, drag.oy, drag.ow, h);
  } else if (drag.mode === 'move') {
    // F4: follow the pointer freely (the item may visually cross band
    // borders); reparent vs clamp-back is decided on pointerup. The band
    // under the item centre is highlighted live (F2).
    const nx = snapGuides(snap(drag.ox + dx, e)),
      ny = snapGuides(snap(drag.oy + dy, e));
    dropBandPath = bandAtPoint(drag.bandRect.x + nx + drag.ow / 2,
      drag.bandRect.y + ny + drag.oh / 2);
    setGeometryLive(drag.path, nx, ny, drag.ow, drag.oh);
  } else {
    let x = drag.ox, y = drag.oy, w = drag.ow, h = drag.oh;
    // Edges snap to the grid, then to guides (an edge close to a guide
    // wins over the grid so guides stay usable with snap on).
    if (drag.handle.includes('w')) { x = Math.min(drag.ox + drag.ow - 8, snapGuides(snap(drag.ox + dx, e))); w = drag.ox + drag.ow - x; }
    if (drag.handle.includes('e')) { const edge = snapGuides(snap(drag.ox + drag.ow + dx, e)); w = Math.max(8, edge - drag.ox); }
    if (drag.handle.includes('n')) { y = Math.min(drag.oy + drag.oh - 8, snapGuides(snap(drag.oy + dy, e))); h = drag.oy + drag.oh - y; }
    if (drag.handle.includes('s')) { const edge = snapGuides(snap(drag.oy + drag.oh + dy, e)); h = Math.max(8, edge - drag.oy); }
    setGeometryLive(drag.path, x, y, w, h);
  }
}
let liveRedrawPending = false;
let liveRedrawGen = 0;
/* Shared frame coalescer for the interactions that only repaint (guides,
   band reorder): their pointer handlers used to call buildCanvas() on every
   event, which is what made those drags visibly jerkier than item drags. */
let canvasRefreshPending = false;
function requestCanvasRefresh() {
  if (canvasRefreshPending) return;
  canvasRefreshPending = true;
  requestAnimationFrame(() => {
    canvasRefreshPending = false;
    buildCanvas();
  });
}
function setGeometryLive(path, x, y, w, h) {
  const res = resolve(path);
  if (!res) return;
  const g = res.obj.geometry;
  g[0] = x; g[1] = y; g[2] = w; g[3] = h;
  // Coalesce pointermove redraws to one per frame: the geometry write is
  // synchronous (dragEnd reads it), only the canvas rebuild is deferred.
  if (liveRedrawPending) return;
  liveRedrawPending = true;
  const gen = ++liveRedrawGen;
  requestAnimationFrame(() => {
    liveRedrawPending = false;
    if (gen !== liveRedrawGen) return; // cancelled by dragEnd
    buildCanvas();
  });
}
async function dragEnd(e) {
  window.removeEventListener('pointermove', dragMove);
  window.removeEventListener('pointerup', dragEnd);
  if (!drag) return;
  // Apply a pointer sample that was still waiting for its frame, so the
  // last few pixels of the gesture are not silently dropped.
  if (dragLast) dragFrame(dragLast);
  const d = drag;
  drag = null;
  dragLast = null;   // drops any pointer sample still queued for rAF
  dropBandPath = null;
  rulerMark = { x: -1, y: -1 };
  // Cancel a coalesced redraw still in flight: the geometry is about to be
  // reverted (or committed through applyOp), so a stale frame would flash
  // the pre-drag position for one rAF tick.
  liveRedrawGen++;
  liveRedrawPending = false;
  const res = resolve(d.path);
  const g = res ? res.obj.geometry : null;
  // Capture the drop state FIRST (the live preview), then revert the
  // frontend model so the undo snapshot taken by applyOp is the
  // pre-drag state, not the mid-drag position.
  const endX = g ? g[0] : d.ox;
  const endY = g ? g[1] : d.oy;
  const endW = g ? g[2] : d.ow;
  const endH = g ? g[3] : d.oh;
  if (g) { g[0] = d.ox; g[1] = d.oy; g[2] = d.ow; g[3] = d.oh; }
  if (d.mode === 'move') {
    // F4 drop decision: did the item centre land inside another band?
    const startBand = d.path.replace(/\.items\[\d+\]$/, '');
    const cx = d.bandRect.x + endX + d.ow / 2;
    const cy = d.bandRect.y + endY + d.oh / 2;
    const target = bandAtPoint(cx, cy);
    if (target && target !== startBand) {
      // Reparent: position relative to the target band, clamped (F3).
      const tr = bandScreenRectOf(target);
      const nx = Math.min(Math.max(0, tr.w - d.ow),
        Math.max(0, endX + d.bandRect.x - tr.x));
      const ny = Math.min(Math.max(0, tr.h - d.oh),
        Math.max(0, endY + d.bandRect.y - tr.y));
      const out = await applyOp({
        op: 'moveItemToBand', path: d.path,
        band: target, x: nx, y: ny
      }, true);
      if (out) {
        // The item was appended at the end of the target band.
        const tr2 = resolve(target);
        if (tr2) select(target + '.items[' + (tr2.obj.items.length - 1) + ']');
      }
      return;
    }
    // No reparent: clamp back into the starting band (F3). An oversized
    // item collapses to (0,0) but never changes the band height.
    const nx = Math.min(Math.max(0, d.bandRect.w - d.ow), Math.max(0, endX));
    const ny = Math.min(Math.max(0, d.bandRect.h - d.oh), Math.max(0, endY));
    await applyOp({
      op: 'setGeometry', path: d.path, x: nx, y: ny,
      w: d.ow, h: d.oh
    }, true);
    return;
  }
  await applyOp({
    op: 'setGeometry', path: d.path,
    x: endX, y: endY, w: endW, h: endH
  }, true);
}

/* ─── band reorder drag (dragging a band = changing its order) ──── */

function startBandDrag(e, bandPath) {
  const svg = $('canvas');
  const r = canvasRect();
  bandDrag = {
    path: bandPath,
    rect: bandScreenRectOf(bandPath),
    sy: e.clientY,
    py: px2pt(e.clientY - r.top),
    dy: 0,
    insIndex: null,
    insY: null,
    active: false
  };
  bandLast = null;
  bandPending = false;
  window.addEventListener('pointermove', bandDragMove);
  window.addEventListener('pointerup', bandDragEnd);
  e.preventDefault();
}

/* Insertion index of the dragged band inside its container: the number
   of sibling bands whose vertical centre lies above the dragged top
   edge. Returns the target index and the gap's y for the insertion
   line. */
function bandInsertion(contPath, curIndex, topY) {
  const arr = bandArrayAt(contPath);
  if (!arr) return { idx: curIndex, y: null };
  const others = [];
  for (let i = 0; i < arr.length; i++) if (i !== curIndex) others.push(i);
  let idx = 0;
  for (const i of others) {
    const br = bandScreenRectOf(contPath + '[' + i + ']');
    if (br && topY > br.y + br.h / 2) idx++;
  }
  if (!others.length) return { idx: 0, y: null };
  let y;
  if (idx >= others.length) {
    const br = bandScreenRectOf(contPath + '[' + others[others.length - 1] + ']');
    y = br ? br.y + br.h : null;
  } else {
    const br = bandScreenRectOf(contPath + '[' + others[idx] + ']');
    y = br ? br.y : null;
  }
  return { idx: idx, y: y };
}

let bandLast = null;
let bandPending = false;
function bandDragMove(e) {
  if (!bandDrag) return;
  if (!bandDrag.active) {
    // Threshold: a tiny movement is still a click (select), only a
    // deliberate pull starts the reorder drag.
    if (Math.abs(e.clientY - bandDrag.sy) > 3 * zoom) bandDrag.active = true;
    else return;
  }
  bandLast = { x: e.clientX, y: e.clientY };
  if (bandPending) return;
  bandPending = true;
  requestAnimationFrame(() => {
    bandPending = false;
    if (bandDrag === null || bandLast === null) return;
    bandFrame(bandLast);
  });
}
function bandFrame(p) {
  const r = canvasRect();
  bandDrag.dy = px2pt(p.y - r.top) - bandDrag.py;
  rulerMark = { x: px2pt(p.x - r.left), y: px2pt(p.y - r.top) };
  const contPath = bandDrag.path.replace(/\[(\d+)\]$/, '');
  const curIndex = +bandDrag.path.match(/\[(\d+)\]$/)[1];
  const ins = bandInsertion(contPath, curIndex, bandDrag.rect.y + bandDrag.dy);
  bandDrag.insIndex = ins.idx;
  bandDrag.insY = ins.y;
  buildCanvas();
}

async function bandDragEnd(e) {
  window.removeEventListener('pointermove', bandDragMove);
  window.removeEventListener('pointerup', bandDragEnd);
  if (!bandDrag) return;
  if (bandLast && bandDrag.active) bandFrame(bandLast);
  bandLast = null;
  const d = bandDrag;
  bandDrag = null;
  rulerMark = { x: -1, y: -1 };
  buildCanvas();
  if (!d.active || d.insIndex === null) return; // it was a plain click
  const contPath = d.path.replace(/\[(\d+)\]$/, '');
  const curIndex = +d.path.match(/\[(\d+)\]$/)[1];
  if (d.insIndex === curIndex) return;
  // The gap distance becomes one request that performs the whole chain of
  // adjacent swaps server-side: a per-swap loop cost N round trips, N full
  // model downloads and N undo entries for a single drag (a five-slot
  // reorder then needed five undoes).
  const dir = d.insIndex < curIndex ? 'up' : 'down';
  const steps = Math.abs(d.insIndex - curIndex);
  const out = await applyOp({
    op: 'moveBandN', path: d.path, dir: dir, steps: steps
  }, true);
  if (out && out.path) select(out.path);
}

function select(path, additive) {
  if (additive && path !== 'page') {
    // Shift+click: toggle membership in the group selection used by the
    // align tools; the clicked item is also the primary selection. Keep
    // the previous primary in the group so it stays highlighted.
    if (selection && selection !== 'page' && selection !== path)
      selectedSet.add(selection);
    if (selectedSet.has(path)) selectedSet.delete(path);
    else selectedSet.add(path);
    selection = path;
  } else {
    selection = path;
    selectedSet.clear();
  }
  propsStale = false; // a deliberate re-selection always rebuilds the sheet
  buildTree(); buildCanvas(); buildProps();
  updateButtons();
}

function setZoom(z) {
  zoom = Math.min(2.5, Math.max(0.25, z));
  $('zoomInput').value = Math.round(zoom * 100);
  invalidateCanvasBox(); // the page box changes size, and so its position
  buildCanvas();
}

/* First demo row of the active source, used to substitute $D{} values on
   the design canvas so the layout shows real-looking content; the render
   backends use the full data at preview time.
   sampleText() runs per Text item per frame, so the parse is memoised on
   (source name, text): without it a drag over a text-heavy report
   re-parsed the whole data set thousands of times a second. */
let sampleCache = { key: null, text: null, row: null };
/* Expanded-template memo (content -> display text). buildTree() and
   buildCanvas() both run sampleText() over every Text item on each
   redraw, so the same handful of strings used to be regex-scanned twice
   per frame. Invalidated with the row cache, and at latest after a second
   so the $V{date}/$V{time} placeholders keep ticking. */
let sampleTextCache = new Map();
let sampleTextAt = 0;
let sampleTextGen = 0;
/* Bumped whenever the memoised row is re-parsed (data edited, source
   switched) so the expansion cache cannot outlive the data it came from. */
let sampleGen = 0;
function sampleRow() {
  const text = (dataSources && dataSources[activeSource]) || '[]';
  if (sampleCache.key === activeSource && sampleCache.text === text)
    return sampleCache.row;
  let row = {};
  try {
    const arr = JSON.parse(text);
    const first = Array.isArray(arr) ? arr[0] : arr;
    if (first && typeof first === 'object') row = first;
  } catch (e) { row = {}; } // a half-typed JSON editor buffer is not an error
  sampleCache = { key: activeSource, text: text, row: row };
  ++sampleGen;
  return row;
}
/* Substitute demo values into a template string for the design canvas
   ($D{col} from the first data row, page system variables, aggregates
   shown as Σ; $E{} scripts stay as written). */
function sampleText(t) {
  if (!t) return t;
  // Ask for the row first (its hit path is an identity check) so a data
  // edit bumps sampleGen before the expansion cache is consulted.
  const row = sampleRow();
  const now = Date.now();
  if (sampleTextGen !== sampleGen || now - sampleTextAt > 1000) {
    sampleTextCache.clear();
    sampleTextGen = sampleGen;
    sampleTextAt = now;
  }
  else if (sampleTextCache.has(t)) return sampleTextCache.get(t);
  const d = new Date(now);
  const out = t
    .replace(/\$D\{([^}]+)\}/g, (m, col) =>
      (row[col] !== undefined && row[col] !== null) ? String(row[col]) : m)
    .replace(/\$V\{page\}/g, '1')
    .replace(/\$V\{pageCount\}/g, '1')
    .replace(/\$V\{date\}/g, d.toISOString().slice(0, 10))
    .replace(/\$V\{time\}/g, d.toTimeString().slice(0, 8))
    .replace(/\$S\{[^}]*\}/g, 'Σ');
  sampleTextCache.set(t, out);
  return out;
}
