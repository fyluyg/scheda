//********************************************************************
// scheda designer: band/widget palettes, placement mode and the
// placement ghost (served at /js/palette.js).
//
// Loaded after canvas.js. The placement flow is shared by three entry
// points (palette click, canvas click, HTML5 drag & drop) and always
// converges on placeItemAt(bandPath, kind, clientX, clientY).
//********************************************************************
'use strict';
/* Toggle the widget palette. While active, clicking a band places a new
   item of that kind at the click position; a dashed ghost follows the
   pointer until the click (or Esc). */
function setPlaceKind(kind) {
  placeKind = (placeKind === kind) ? null : kind;
  const btns = document.querySelectorAll('#widgetPalette button.lwidget');
  for (const b of btns) b.classList.toggle('active', !!placeKind &&
    b.dataset.kind === placeKind);
  $('canvas').classList.toggle('placing', !!placeKind);
  if (!placeKind) {
    hideGhost();
    dropBandPath = null;  // drop the band highlight too (F2)
    buildCanvas();
  }
  setStatus(placeKind ? 'Place ' + placeKind + ': click inside a band (Esc to cancel)'
    : 'OK');
}

/* ─── ghost outline during placement / palette drag ─────────────── */
const ITEM_DEFS = {
  Text: [120, 30], Shape: [80, 30], Image: [100, 40],
  Chart: [140, 70], Barcode: [100, 30], SubReport: [160, 60],
  Table: [220, 100]
};
let ghost = null; // {bandPath, kind, x, y}
let dragKind = null; // widget kind being dragged from the palette
function hideGhost() {
  const g = document.getElementById('ghost');
  if (g) g.remove();
  ghost = null;
}
/* Snap the pointer to a valid item slot inside `bandPath` and move the
   ghost there (F3: clamped inside the band, oversized widgets fall to
   the top-left corner and prompt the user to grow the band). */
function updateGhost(bandPath, kind, clientX, clientY) {
  const br = bandScreenRectOf(bandPath);
  if (!br) return;
  const rect = canvasRect();
  const d = ITEM_DEFS[kind] || [120, 30];
  let x = snap(px2pt(clientX - rect.left) - br.x - d[0] / 2);
  let y = snap(px2pt(clientY - rect.top) - br.y - d[1] / 2);
  x = Math.min(Math.max(0, br.w - d[0]), Math.max(0, x));
  y = Math.min(Math.max(0, br.h - d[1]), Math.max(0, y));
  if (d[0] > br.w || d[1] > br.h)
    setStatus('Widget does not fit the band - grow the band first', true);
  let g = document.getElementById('ghost');
  if (!g) {
    g = el('rect', { id: 'ghost' });
    $('canvas').appendChild(g);
  }
  g.setAttribute('x', br.x + x);
  g.setAttribute('y', br.y + y);
  g.setAttribute('width', d[0]);
  g.setAttribute('height', d[1]);
  ghost = { bandPath: bandPath, kind: kind, x: x, y: y };
}

/* Place one item of `kind` into `bandPath` with the pointer at
   (clientX, clientY); `ghost` supplies the last snapped slot when the
   coordinates are null (DnD drop with stale coordinates). */
async function placeItemAt(bandPath, kind, clientX, clientY) {
  const br = bandScreenRectOf(bandPath);
  if (!br) return;
  const d = ITEM_DEFS[kind] || [120, 30];
  let x, y;
  if (ghost && ghost.bandPath === bandPath && ghost.kind === kind) {
    x = ghost.x; y = ghost.y;
  } else {
    const rect = canvasRect();
    x = snap(px2pt(clientX - rect.left) - br.x - d[0] / 2);
    y = snap(px2pt(clientY - rect.top) - br.y - d[1] / 2);
    x = Math.min(Math.max(0, br.w - d[0]), Math.max(0, x));
    y = Math.min(Math.max(0, br.h - d[1]), Math.max(0, y));
  }
  if (d[0] > br.w || d[1] > br.h)
    setStatus('Widget does not fit the band - grow the band first', true);
  // One op, one round trip, one undo step (the server adds and positions
  // the item together).
  const out = await applyOp({
    op: 'placeItem', parent: bandPath, kind: kind,
    x: x, y: y, w: d[0], h: d[1]
  }, true);
  if (out && out.path) select(out.path);
}

/* Place a new item of `placeKind` into a band at the pointer position. */
async function placeInBand(bandPath, e) {
  if (!placeKind) return;
  await placeItemAt(bandPath, placeKind, e.clientX, e.clientY);
  setPlaceKind(placeKind);  // one-shot: leave placement mode
}

/* ─── band / widget palette definitions ──────────────────────────── */
const BAND_GROUPS = [
  ['Page chrome', [
    ['PageHeader', 'Repeats at the top of every page'],
    ['PageFooter', 'Repeats at the bottom of every page']]],
  ['Report', [
    ['ReportHeader', 'Printed once, before the data rows'],
    ['ReportFooter', 'Printed once, after all data rows']]],
  ['Data', [
    ['DataHeader', 'Header above the data rows'],
    ['Data', 'Repeats once per data row'],
    ['DataFooter', 'Summary below the data rows']]],
  ['Grouping', [
    ['GroupHeader', 'Header of each group'],
    ['GroupFooter', 'Summary of each group']]],
  ['SubDetail', [
    ['SubDetailHeader', 'Header of the sub-detail'],
    ['SubDetailBand', 'Master-detail child band'],
    ['SubDetailFooter', 'Footer of the sub-detail']]],
  ['Special', [
    ['TearOffBand', 'Forces a page break after itself']]]
];
const WIDGET_GROUPS = [
  ['Text', [
    ['Text', '\u2B1C', 'Label, field or expression text']]],
  ['Drawing', [
    ['Shape', '\u25A1', 'Line, rectangle or ellipse'],
    ['Image', '\uD83D\uDDBC', 'Picture from file or URL'],
    ['Chart', '\u25C8', 'Bar, line or pie chart'],
    ['Barcode', '\u2261', '1D/2D barcode (Zint)']]],
  ['Composite', [
    ['SubReport', '\u229E', 'Nested external report'],
    ['Table', '\u25A6', 'Grid expanded from columns']]]
];
function buildBandPalette() {
  const host = $('bandPalette');
  host.innerHTML = '';
  for (const [group, bands] of BAND_GROUPS) {
    const g = document.createElement('div');
    g.className = 'lgroup';
    g.textContent = group;
    host.appendChild(g);
    for (const [type, desc] of bands) {
      const b = document.createElement('button');
      b.className = 'lband';
      b.title = 'Insert a ' + type + ' band';
      const n = document.createElement('span');
      n.className = 'name';
      n.textContent = type;
      const d = document.createElement('span');
      d.className = 'desc';
      d.textContent = desc;
      b.appendChild(n);
      b.appendChild(d);
      b.onclick = () => opAddBand(type);
      host.appendChild(b);
    }
  }
}
function buildWidgetPalette() {
  const host = $('widgetPalette');
  host.innerHTML = '';
  // Plugin element aliases (schema.aliasKinds, plugin authoring tags
  // registered by --plugin): appended as their own group so plugin
  // authoring tags are draggable/placeable like built-in widgets. The
  // engine creates the aliased built-in kind and keeps the tag as the
  // upgrade marker, so exports reproduce the plugin element.
  const groups = WIDGET_GROUPS.slice();
  const aliases = (schema && schema.aliasKinds) || [];
  if (aliases.length) groups.push(['Plugin', aliases.map(k => [k, '\u25A3',
    'Plugin element (' + k + ')'])]);
  for (const [group, widgets] of groups) {
    const g = document.createElement('div');
    g.className = 'lgroup';
    g.textContent = group;
    host.appendChild(g);
    for (const [kind, ico, desc] of widgets) {
      const b = document.createElement('button');
      b.className = 'lwidget';
      b.dataset.kind = kind;
      b.title = 'Place a ' + kind + ' widget';
      const i = document.createElement('span');
      i.className = 'ico';
      i.textContent = ico;
      const m = document.createElement('span');
      m.className = 'meta';
      const n = document.createElement('span');
      n.className = 'name';
      n.textContent = kind;
      const d = document.createElement('span');
      d.className = 'desc';
      d.textContent = desc;
      m.appendChild(n);
      m.appendChild(d);
      b.appendChild(i);
      b.appendChild(m);
      b.onclick = () => setPlaceKind(kind);
      // HTML5 drag source: drop the widget straight onto the canvas.
      b.draggable = true;
      b.addEventListener('dragstart', (e) => {
        e.dataTransfer.setData('text/plain', kind);
        e.dataTransfer.effectAllowed = 'copy';
        dragKind = kind;
      });
      host.appendChild(b);
    }
  }
}
function showLeftPane(name) {
  for (const p of ['bands', 'widgets']) {
    $('pane' + p[0].toUpperCase() + p.slice(1)).style.display =
      p === name ? 'block' : 'none';
    $('ltab' + p[0].toUpperCase() + p.slice(1)).className =
      'ltab' + (p === name ? ' active' : '');
  }
}

/* ─── palette view toggle (grid / list, popup menu) ─────────────── */
function setPaletteView(v) {
  $('viewGridBtn').classList.toggle('active', v === 'grid');
  $('viewListBtn').classList.toggle('active', v === 'list');
  $('bandPalette').classList.toggle('grid', v === 'grid');
  $('widgetPalette').classList.toggle('grid', v === 'grid');
}
function toggleViewMenu(force) {
  const m = $('viewMenu');
  const show = force === undefined ? m.style.display === 'none' : force;
  m.style.display = show ? '' : 'none';
}
