//********************************************************************
// scheda designer: application core (state, API, undo/redo, tree,
// refresh, toolbar wiring, bootstrap).
//
// Served at /js/app.js. Loaded first; the other scripts (canvas.js,
// palette.js, panels.js) extend the global scope and are wired together
// at the bottom of panels.js.
//********************************************************************
'use strict';
/* ─── state ──────────────────────────────────────────────────────── */
let model = null;            // authoritative model (mirrored from server)
let schema = null;           // engine property schema
let selection = 'page';      // selected object path
let selectedSet = new Set(); // shift-click multi-selection (item paths)
let undoStack = [];          // model JSON snapshots
let redoStack = [];
let mode = 'design';         // 'design' | 'preview'
let zoom = 0.75;
let dataSources = {};        // named JSON data sources: {name: text}
let activeSource = 'rows';   // source shown in the editor panel
let placeKind = null;        // item kind to place on the next canvas click
let connSel = null;          // connection name being edited
let querySel = null;         // query name being edited
let scriptIdx = 0;           // script block shown in the scripts editor
let scriptDirty = false;     // the script textarea has unsaved edits
let previewTimer = null;
let busy = false;        // an undo/redo restore is in flight (prevents
// overlapping async model replacements)
const GRID = 5;              // snap grid in pt
let snapOn = true;           // snap toolbar toggle (Alt inverts while dragging)
try { snapOn = localStorage.getItem('scheda:snap') !== 'off'; } catch (e) { }

/* ─── helpers ────────────────────────────────────────────────────── */
const $ = (id) => document.getElementById(id);
const esc = (s) => String(s).replace(/[&<>"']/g, (c) =>
  ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const PAGE_W = () => model.page.width, PAGE_H = () => model.page.height;

function setStatus(text, isError) {
  $('status').textContent = text;
  $('status').className = isError ? 'error' : '';
}

async function api(path, body) {
  const res = await fetch(path, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: body === undefined ? undefined : JSON.stringify(body)
  });
  const out = await res.json();
  if (!out.ok) throw new Error(out.error || (path + ' failed'));
  return out;
}

/* Resolve a path into the model tree. Returns
 * {type:'page'|'band'|'item', obj, band, bandPath} or null. */
function resolve(path) {
  if (path === 'page') return { type: 'page', obj: model.page };
  const re = /^page\.(bands\[(\d+)\])\.?/;
  let rest = path;
  let m = re.exec(rest);
  if (!m) return null;
  let band = model.page.bands[+m[2]];
  if (!band) return null;
  const bandPath = 'page.bands[' + m[2] + ']';
  rest = rest.slice(m[0].length);
  let obj = band;
  if (rest === '') return { type: 'band', obj: band, band, bandPath };
  while (rest.length) {
    let mm = /^(?:items|bands)\[(\d+)\]\.?/.exec(rest);
    if (!mm) return null;
    if (!obj) return null;
    const idx = +mm[1];
    if (mm[0][0] === 'i') obj = obj.items[idx];
    else { band = obj.bands[idx]; obj = band; }
    rest = rest.slice(mm[0].length);
  }
  return { type: (obj && obj.kind) ? 'item' : 'band', obj, band, bandPath };
}

/* Read a displayable property value from an object (props or font/shape/type). */
function getProp(obj, name) {
  if (!obj) return '';
  // The report name lives on the model root (the XML stores it as
  // <Report name="...">), not inside the page object the schema
  // lists it under.
  if (name === 'name' && obj === model.page) return model.name || '';
  if (obj.props && name in obj.props) return obj.props[name];
  if (obj.kind === 'Text' && obj.font) {
    if (name === 'fontFamily') return obj.font.family || '';
    if (name === 'fontSize') return String(obj.font.size);
    if (name === 'bold' || name === 'italic' || name === 'underline')
      return obj.font[name] ? 'true' : 'false';
  }
  if (name === 'shape') return obj.shape || '';
  if (name === 'type' && obj.kind === 'Chart') return obj.type || '';
  if (name === 'type') return obj.type || '';
  // The page object carries its fields directly (no props map).
  if (name in obj) {
    const v = obj[name];
    if (v === null || v === undefined) return '';
    return typeof v === 'object' ? '' : String(v);
  }
  return '';
}

function kindOf(path) {
  const r = resolve(path);
  if (!r) return 'Page';
  if (r.type === 'page') return 'Page';
  if (r.type === 'band') return 'Band';
  return r.obj.kind;
}

function labelFor(path) {
  if (path === 'page') return model.name || 'Page';
  const r = resolve(path);
  if (!r) return path;
  const o = r.obj;
  if (o.kind === 'Text') {
    const t = sampleText(getProp(o, 'content'));
    return (t ? t.slice(0, 24) : 'Text');
  }
  return o.kind || o.type || 'band';
}

/* ─── server round-trips ─────────────────────────────────────────── */
async function loadModel() {
  const res = await fetch('/api/model');
  model = await res.json();
  const dres = await (await fetch('/api/data')).json();
  dataSources = (dres && dres.sources) || {};
  if (!Object.keys(dataSources).length) dataSources = { rows: '[]' };
  activeSource = (dres && dres.main && dataSources[dres.main] !== undefined)
    ? dres.main : Object.keys(dataSources)[0];
  $('dataText').value = dataSources[activeSource] || '';
}
async function loadSchema() {
  schema = await (await fetch('/api/schema')).json();
}

async function applyOp(body, isUndoable) {
  // F7: block undo/redo/delete while the op is in flight. Without this,
  // an undo clicked mid-request restores an older snapshot that the
  // returning response then overwrites (async model race). Undo/redo
  // clicks made during the window are queued, not dropped (see undo()).
  busy = true;
  updateButtons();
  // Only undoable edits need the snapshot; serialising a large model on
  // every throwaway request was pure overhead.
  const before = isUndoable ? JSON.stringify(model) : null;
  let out;
  try {
    out = await api('/api/op', body);
  } catch (e) {
    setStatus(String(e.message), true);
    busy = false;
    updateButtons();
    flushPending();
    return null;
  }
  busy = false;
  model = out.model;
  if (isUndoable && out.changed) {
    undoStack.push(before);
    if (undoStack.length > 100) undoStack.shift();
    redoStack = [];
  }
  refreshAll();
  setStatus('OK');
  flushPending();
  return out;
}

async function restoreModel(snapshot) {
  try {
    const out = await api('/api/model', JSON.parse(snapshot));
    model = out.model;
    refreshAll();
    setStatus('OK');
  } catch (e) { setStatus(String(e.message), true); }
  busy = false;
  updateButtons();
  flushPending();
}

/* Undo/redo clicks made while an op is in flight: the buttons stay
   clickable and queue the intent instead of dropping it (F7). */
let pendingUndo = 0;
let pendingRedo = 0;
function undo() {
  if (busy) { pendingUndo++; return; }
  if (!undoStack.length) return;
  busy = true;
  updateButtons();
  redoStack.push(JSON.stringify(model));   // stacks mutate synchronously;
  const snap = undoStack.pop();            // the restore is serialised via
  restoreModel(snap);                      // the `busy` flag
}
function redo() {
  if (busy) { pendingRedo++; return; }
  if (!redoStack.length) return;
  busy = true;
  updateButtons();
  undoStack.push(JSON.stringify(model));
  const snap = redoStack.pop();
  restoreModel(snap);
}
function flushPending() {
  if (busy) return;
  if (pendingRedo > 0) {
    pendingRedo--;
    if (!redoStack.length) { updateButtons(); return; }
    busy = true;
    updateButtons();
    undoStack.push(JSON.stringify(model));
    const snap = redoStack.pop();
    restoreModel(snap);
    return;
  }
  while (pendingUndo > 0) {
    pendingUndo--;
    if (!undoStack.length) { updateButtons(); break; }
    busy = true;
    updateButtons();
    redoStack.push(JSON.stringify(model));
    const snap = undoStack.pop();
    restoreModel(snap);
  }
}

/* ─── object tree ────────────────────────────────────────────────── */
function buildTree() {
  const root = $('tree');
  root.innerHTML = '';
  const add = (label, path, child, kind) => {
    const d = document.createElement('div');
    d.className = 'tnode' + (child ? ' child' : '') + (path === selection ? ' selected' : '');
    d.textContent = label;
    if (kind) {
      const k = document.createElement('span');
      k.className = 'kind';
      k.textContent = kind;
      d.appendChild(k);
    }
    d.onclick = () => { select(path); };
    root.appendChild(d);
    if (path === selection) d.scrollIntoView({ block: 'nearest' });
  };
  add(model.name || 'Page', 'page', false, 'page');
  const walkBands = (bands, prefix, indent) => {
    bands.forEach((b, i) => {
      const p = prefix + '[' + i + ']';
      add(b.type || 'Band', p, indent, 'band');
      (b.items || []).forEach((it, j) =>
        add(labelFor(p + '.items[' + j + ']'), p + '.items[' + j + ']', true, it.kind));
      walkBands(b.bands || [], p + '.bands', true);
    });
  };
  walkBands(model.page.bands, 'page.bands', false);
}

/* ─── preview ────────────────────────────────────────────────────── */
async function renderPreview() {
  try {
    const out = await api('/api/render', {
      main: activeSource,
      sources: dataSources
    });
    $('previewFrame').srcdoc = out.html;
    $('previewInfo').textContent = out.pages + ' page(s)';
    setStatus('Preview: ' + out.pages + ' page(s)');
  } catch (e) {
    setStatus(String(e.message), true);
    if (typeof showScriptError === 'function')
      showScriptError(String(e.message));
  }
}
async function exportPreview(fmt) {
  try {
    const out = await api('/api/export', { format: fmt });
    for (const f of out.files) {
      const a = document.createElement('a');
      a.href = 'data:' + f.mime + ';base64,' + f.base64;
      a.download = f.name;
      document.body.appendChild(a);
      a.click();
      a.remove();
    }
    setStatus('Exported ' + out.files.length + ' file(s)');
  } catch (e) {
    setStatus(String(e.message), true);
  }
}
function schedulePreview() {
  if (mode !== 'preview') return;
  if (previewTimer) clearTimeout(previewTimer);
  previewTimer = setTimeout(renderPreview, 700);
}
function setMode(m) {
  mode = m;
  $('designTab').className = 'tab' + (m === 'design' ? ' active' : '');
  $('previewTab').className = 'tab' + (m === 'preview' ? ' active' : '');
  $('previewHost').style.display = m === 'preview' ? 'flex' : 'none';
  $('previewHost').style.flexDirection = 'column';
  if (m === 'preview') renderPreview();
  else if (!placeKind) setStatus('Design');
}

/* ─── draft autosave (localStorage) ──────────────────────────────── */
// Every model or data change schedules a throttled snapshot into
// localStorage; the next session restores it, so an unsaved report
// survives a page reload. A successful Save clears the draft (the file
// on disk is then authoritative).
const DRAFT_KEY = 'scheda:draft';
let draftTimer = null;
function scheduleDraftSave() {
  if (draftTimer) clearTimeout(draftTimer);
  draftTimer = setTimeout(() => {
    draftTimer = null;
    try {
      localStorage.setItem(DRAFT_KEY, JSON.stringify({
        saved: Date.now(),
        model: model,
        sources: dataSources,
        main: activeSource
      }));
    } catch (e) { /* quota / disabled: drafting is best-effort */ }
  }, 600);
}
function clearDraft() {
  if (draftTimer) { clearTimeout(draftTimer); draftTimer = null; }
  try { localStorage.removeItem(DRAFT_KEY); } catch (e) { /* ignore */ }
}
/* Restore the draft over whatever the server holds: the draft is always
   the latest edited state, and the server model is re-synced so render
   works immediately. Returns true when a draft existed (so init() can
   skip the generic ready message). */
async function restoreDraft() {
  let draft = null;
  try { draft = JSON.parse(localStorage.getItem(DRAFT_KEY)); }
  catch (e) { draft = null; }
  if (!draft || !draft.model) return false;
  try {
    const out = await api('/api/model', draft.model);
    model = out.model;
    if (draft.sources && typeof draft.sources === 'object')
      dataSources = draft.sources;
    if (!Object.keys(dataSources).length) dataSources = { rows: '[]' };
    if (!draft.main || dataSources[draft.main] === undefined)
      activeSource = Object.keys(dataSources)[0];
    else activeSource = draft.main;
    $('dataText').value = dataSources[activeSource] || '';
    setStatus('Draft restored');
  } catch (e) {
    setStatus('Draft restore failed: ' + String(e.message), true);
  }
  return true;
}

/* ─── refresh / toolbar ops ──────────────────────────────────────── */
/* True while the caret sits in a property editor. Rebuilding that panel
   replaces the <input> under focus, which drops the caret, discards an
   in-progress number spin and closes the native colour picker - so the
   refresh is deferred until the field loses focus. */
function inPropsPanel() {
  const a = document.activeElement;
  const host = $('props');
  return !!(a && a !== document.body && host && host.contains(a));
}
let propsStale = false;
function refreshAll() {
  if (!resolve(selection)) selection = 'page';
  buildTree(); buildCanvas();
  if (inPropsPanel()) propsStale = true;
  else buildProps();
  refreshDataPanel(); updateButtons();
  schedulePreview();
  scheduleDraftSave();
}
function updateButtons() {
  // Undo/redo stay clickable while an op is in flight; a click made
  // during the busy window is queued instead of dropped (F7).
  $('undoBtn').disabled = !undoStack.length;
  $('redoBtn').disabled = !redoStack.length;
  $('delBtn').disabled = selection === 'page';
  const r = resolve(selection);
  const isItem = !!(r && r.type === 'item');
  $('frontBtn').disabled = !isItem;
  $('backBtn').disabled = !isItem;
}
async function opAddBand(type) {
  // Insert at page level unless the selection can host nested bands.
  let parent = 'page';
  const r = resolve(selection);
  if (r && r.type === 'band' && r.obj.type === 'SubDetailBand') {
    parent = selection;
  } else if (r && r.type === 'item' && r.band &&
    r.band.type === 'SubDetailBand') {
    parent = r.bandPath;
  }
  const out = await applyOp({ op: 'addBand', parent: parent, type: type }, true);
  if (out && out.path) select(out.path);
}
async function opDelete() {
  if (selection === 'page' || busy) return;
  const before = selection;
  await applyOp({ op: 'remove', path: selection }, true);
  if (selection === before) select('page');
}
/* Reorder the selected item inside its band (z-order): 'front' paints
   above all siblings (useful for watermarks layered on top), 'back'
   below all (a rotated text watermark at the very back). */
async function moveZ(dir) {
  const r = resolve(selection);
  if (!r || r.type !== 'item') {
    setStatus('Select an item first', true);
    return;
  }
  await applyOp({ op: 'moveItem', path: selection, dir: dir }, true);
}
/* Align the multi-selected items as one atomic group against their union
   bounding box (shift+click items to extend the selection). */
function alignSelection(mode) {
  const r = resolve(selection);
  if (!r || r.type !== 'item') {
    setStatus('Select items first (shift+click)', true);
    return;
  }
  const paths = [selection];
  for (const p of selectedSet) if (p !== selection) paths.push(p);
  if (paths.length < 2) {
    setStatus('Select at least two items (shift+click)', true);
    return;
  }
  applyOp({ op: 'alignItems', paths: paths, mode: mode }, true);
}
/* Clone the selected item and select the copy (Ctrl+D). */
async function opDuplicate() {
  const r = resolve(selection);
  if (!r || r.type !== 'item') {
    setStatus('Select an item first', true);
    return;
  }
  const out = await applyOp({ op: 'duplicateItem', path: selection }, true);
  if (out && out.path) select(out.path);
}
/* Nudge the selected item by the arrow keys: 1pt per press, 5pt with
   shift held (standard designer behaviour). */
async function nudgeItem(dx, dy) {
  const r = resolve(selection);
  if (!r || r.type !== 'item') return;
  const g = r.obj.geometry;
  await applyOp({
    op: 'setGeometry', path: selection,
    x: g[0] + dx, y: g[1] + dy, w: g[2], h: g[3]
  }, true);
}
async function opNew() {
  const fresh = {
    name: 'Untitled', page: {
      width: 595, height: 842,
      marginLeft: 40, marginTop: 40, marginRight: 40, marginBottom: 40,
      bands: []
    }, fonts: {}, styles: {}, connections: [], queries: []
  };
  try {
    const out = await api('/api/model', fresh);
    model = out.model;
    undoStack = []; redoStack = [];
    selection = 'page';
    selectedSet.clear();
    refreshAll();
    setStatus('New report');
  } catch (e) { setStatus(String(e.message), true); }
}
async function opSave() {
  try {
    const out = await api('/api/save', {
      name: model.name,
      main: activeSource, sources: dataSources
    });
    clearDraft();               // the on-disk copy is now authoritative
    setStatus('Saved: ' + out.path);
  } catch (e) { setStatus(String(e.message), true); }
}
/* Load an XML template: pick a file, replace the model on the server,
   then re-sync model + data sources (the server restores the sources
   saved next to the template, e.g. designer_out/report_sources.json). */
async function opLoad() {
  const input = $('loadFile');
  input.value = '';              // allow re-picking the same file
  input.click();
}
async function onLoadFile(e) {
  const f = e.target.files && e.target.files[0];
  if (!f) return;
  try {
    const text = await f.text();
    await api('/api/load', { xml: text });
    undoStack = []; redoStack = [];
    selection = 'page';
    selectedSet.clear();
    await loadModel();           // also re-syncs dataSources / dataText
    refreshAll();
    setStatus('Loaded ' + f.name);
  } catch (err) {
    setStatus(String(err.message || err), true);
  }
}

/* ─── toolbar wiring ─────────────────────────────────────────────── */
function wire() {
  $('newBtn').onclick = opNew;
  $('loadBtn').onclick = opLoad;
  $('loadFile').onchange = onLoadFile;
  $('saveBtn').onclick = opSave;
  $('undoBtn').onclick = undo;
  $('redoBtn').onclick = redo;
  $('delBtn').onclick = opDelete;
  $('dupBtn').onclick = opDuplicate;
  $('frontBtn').onclick = () => moveZ('front');
  $('backBtn').onclick = () => moveZ('back');
  $('alignLeftBtn').onclick = () => alignSelection('left');
  $('alignHCenterBtn').onclick = () => alignSelection('hcenter');
  $('alignRightBtn').onclick = () => alignSelection('right');
  $('alignTopBtn').onclick = () => alignSelection('top');
  $('alignVCenterBtn').onclick = () => alignSelection('vcenter');
  $('alignBottomBtn').onclick = () => alignSelection('bottom');
  $('distHBtn').onclick = () => alignSelection('hdistribute');
  $('distVBtn').onclick = () => alignSelection('vdistribute');
  /* Zoom percent is editable: Enter or blur applies the typed value,
     clamped to [25, 250]; anything invalid snaps back to the current
     zoom (setZoom rewrites the input). */
  const zi = $('zoomInput');
  zi.onchange = () => {
    const v = parseInt(zi.value, 10);
    if (isNaN(v)) { setZoom(zoom); return; }
    setZoom(Math.max(25, Math.min(250, v)) / 100);
  };
  $('ltabBands').onclick = () => showLeftPane('bands');
  $('ltabWidgets').onclick = () => showLeftPane('widgets');
  /* Palette view switch: one button opens a small popup menu; picking
     an option applies it and closes the menu; any outside click closes
     it as well. */
  $('viewMenuBtn').onclick = (e) => { e.stopPropagation(); toggleViewMenu(); };
  $('viewGridBtn').onclick = () => { setPaletteView('grid'); toggleViewMenu(false); };
  $('viewListBtn').onclick = () => { setPaletteView('list'); toggleViewMenu(false); };
  document.addEventListener('click', () => toggleViewMenu(false));
  wireResizer('leftResizer', 'left');
  wireResizer('rightResizer', 'right');
  wireHResizer('leftHResizer', 'objectsPane');
  wireHResizer('rightHResizer', 'propsPanel');
  $('designTab').onclick = () => setMode('design');
  $('previewTab').onclick = () => setMode('preview');
  $('exportPdfBtn').onclick = () => exportPreview('pdf');
  $('exportSvgBtn').onclick = () => exportPreview('svg');
  $('exportPngBtn').onclick = () => exportPreview('png');
  $('printBtn').onclick = async () => {
    setMode('preview');
    try {
      await renderPreview();
      // Native print channel: the server spools the whole report
      // through the OS print dialog (GDI print DC on Windows) - every
      // page, no browser header/footer (URL, date). A 404 means the
      // server predates the endpoint: fall through to the PDF channel.
      const res = await fetch('/api/print', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: '{}'
      });
      if (res.status !== 404) {
        const out = await res.json().catch(() => ({}));
        if (res.ok && out.ok) {
          setStatus('Print job sent to printer');
          return;
        }
        if (res.ok && out.canceled) {
          setStatus('Print canceled');
          return;
        }
        throw new Error((out && out.error) ||
          'Print failed (HTTP ' + res.status + ')');
      }
    } catch (e) {
      setStatus(String(e.message), true);
      return;
    }
    // Legacy fallback: the browser cannot reliably print-preview the
    // srcdoc HTML frame (some builds report "preview not supported"),
    // so print the real PDF instead. The server renders it straight
    // into memory (/api/export-raw, no file on disk), we load it into
    // a hidden frame as a blob URL and hand the PDF viewer its print
    // dialog - the same bytes the user would download.
    try {
      const res = await fetch('/api/export-raw', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ format: 'pdf' })
      });
      if (!res.ok) throw new Error('PDF export failed');
      const url = URL.createObjectURL(await res.blob());
      const f = document.createElement('iframe');
      f.style.cssText = 'position:fixed;left:-9999px;top:0;' +
        'width:1px;height:1px;border:0;visibility:hidden';
      document.body.appendChild(f);
      f.src = url;
      // Give the PDF viewer a beat to initialise before printing;
      // print() blocks while the dialog is open in desktop browsers.
      await new Promise((resolve) => { f.onload = resolve; });
      setTimeout(() => {
        try {
          if (f.contentWindow) {
            f.contentWindow.focus();
            f.contentWindow.print();
          }
        } catch (e) {
          setStatus('Print failed: ' + e.message, true);
        }
        setTimeout(() => {
          f.remove();
          URL.revokeObjectURL(url);
        }, 60000);
      }, 400);
    } catch (e) {
      setStatus(String(e.message), true);
    }
  };
  $('zoomOut').onclick = () => setZoom(zoom / 1.2);
  $('zoomIn').onclick = () => setZoom(zoom * 1.2);
  const snapBtn = $('snapBtn');
  const refreshSnapBtn = () => snapBtn.classList.toggle('active', snapOn);
  refreshSnapBtn();
  snapBtn.onclick = () => {
    snapOn = !snapOn;
    refreshSnapBtn();
    try { localStorage.setItem('scheda:snap', snapOn ? 'on' : 'off'); } catch (e) { }
    setStatus(snapOn ? 'Snap on (5pt grid + guides, hold Alt to bypass)'
      : 'Snap off (hold Alt while dragging to snap)');
  };
  // Ctrl+wheel zooms the canvas in place.
  $('canvasWrap').addEventListener('wheel', (e) => {
    if (!e.ctrlKey) return;
    e.preventDefault();
    setZoom(zoom * (e.deltaY < 0 ? 1.1 : 0.9));
  }, { passive: false });
  /* Live ghost while placing: track the pointer over the canvas and
     snap a dashed outline to the band under it. Registered once here
     (same listener-accumulation concern as the DnD handlers below). */
  const msvg = $('canvas');
  msvg.addEventListener('mousemove', (e) => {
    if (!placeKind) return;
    const rect = canvasRect();
    const bp = bandAtPoint(px2pt(e.clientX - rect.left),
      px2pt(e.clientY - rect.top));
    const prev = dropBandPath;
    dropBandPath = bp;
    if (bp) updateGhost(bp, placeKind, e.clientX, e.clientY);
    else hideGhost();
    if (dropBandPath !== prev) buildCanvas(); // repaint the highlight
  });
  msvg.addEventListener('mouseleave', () => {
    if (!placeKind) return;
    hideGhost();
    if (dropBandPath) { dropBandPath = null; buildCanvas(); }
  });
  /* Guides: pull new ones out of the rulers. Registered once here — the
     ruler canvases are static elements that buildCanvas repaints but never
     replaces. */
  $('rulerTop').addEventListener('pointerdown', (e) => { startGuideCreate(e, 'v'); });
  $('rulerLeft').addEventListener('pointerdown', (e) => { startGuideCreate(e, 'h'); });
  /* Drag & drop from the widget palette straight onto the canvas.
     Registered once here: buildCanvas() wipes the SVG children on every
     redraw, so listeners bound inside it would pile up and one drop
     would create several duplicate items. */
  const dsvg = $('canvas');
  dsvg.addEventListener('dragover', (e) => {
    const kind = e.dataTransfer.getData('text/plain') || dragKind;
    if (!kind) return;
    e.preventDefault();
    e.dataTransfer.dropEffect = 'copy';
    const rect = canvasRect();
    const bp = bandAtPoint(px2pt(e.clientX - rect.left),
      px2pt(e.clientY - rect.top));
    const prev = dropBandPath;
    dropBandPath = bp;
    if (bp) updateGhost(bp, kind, e.clientX, e.clientY);
    if (dropBandPath !== prev) buildCanvas();
  });
  dsvg.addEventListener('drop', async (e) => {
    e.preventDefault();
    const kind = e.dataTransfer.getData('text/plain') || dragKind;
    if (!kind) return;
    const rect = canvasRect();
    const bp = bandAtPoint(px2pt(e.clientX - rect.left),
      px2pt(e.clientY - rect.top));
    if (bp) {
      updateGhost(bp, kind, e.clientX, e.clientY); // feed placeItemAt
      await placeItemAt(bp, kind, e.clientX, e.clientY);
    } else {
      setStatus('Drop inside a band', true);
    }
    dropBandPath = null;
    hideGhost();
  });
  $('dataText').oninput = () => {
    dataSources[activeSource] = $('dataText').value;
    refreshFieldChips();
    refreshDataSummary();
    refreshDataGrid();
    refreshDsError();
    buildCanvas();            // design canvas mirrors the edited data
    schedulePreview();
    scheduleDraftSave();
  };
  $('dsGridBtn').onclick = () => setDsView('grid');
  $('dsTextBtn').onclick = () => setDsView('text');
  /* Global scripts editor: navigate blocks, save edits, add/delete. */
  $('scriptText').oninput = () => { scriptDirty = true; };
  $('scriptSaveBtn').onclick = () => saveScript();
  $('scriptPrevBtn').onclick = () => scriptNav(-1);
  $('scriptNextBtn').onclick = () => scriptNav(1);
  $('scriptAddBtn').onclick = addScript;
  $('scriptDelBtn').onclick = deleteScript;
  /* Scripts sub-tabs: this report's blocks vs the shared library. */
  $('stabReport').onclick = () => setScriptView('report');
  $('stabLibrary').onclick = () => setScriptView('library');
  $('copyToReportBtn').onclick = copyToReport;
  $('copyToLibBtn').onclick = copyToLibrary;
  /* Right panel tabs (Data sources / Connections / Queries). */
  $('dtabSources').onclick = () => showDataTab('sources');
  $('dtabConnections').onclick = () => showDataTab('connections');
  $('dtabQueries').onclick = () => showDataTab('queries');
  wireHResizer('dataHResizer', 'dtabPane', 'dataH');
  /* Apply a property-sheet refresh that was held back while the caret was
     inside a field (see refreshAll/inPropsPanel). */
  document.addEventListener('focusout', (e) => {
    if (!propsStale) return;
    const host = $('props');
    if (host && host.contains(e.target)) { propsStale = false; buildProps(); }
  });
  document.addEventListener('keydown', (e) => {
    if (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA' ||
      e.target.tagName === 'SELECT') return;
    if ((e.ctrlKey || e.metaKey) && e.key === 'z') { e.preventDefault(); undo(); }
    else if ((e.ctrlKey || e.metaKey) && e.key === 'y') { e.preventDefault(); redo(); }
    else if ((e.ctrlKey || e.metaKey) && e.key === 'd') { e.preventDefault(); opDuplicate(); }
    else if (e.key === 'Delete' || e.key === 'Backspace') { e.preventDefault(); opDelete(); }
    else if (e.key === 'ArrowLeft') { e.preventDefault(); nudgeItem(-(e.shiftKey ? 5 : 1), 0); }
    else if (e.key === 'ArrowRight') { e.preventDefault(); nudgeItem(e.shiftKey ? 5 : 1, 0); }
    else if (e.key === 'ArrowUp') { e.preventDefault(); nudgeItem(0, -(e.shiftKey ? 5 : 1)); }
    else if (e.key === 'ArrowDown') { e.preventDefault(); nudgeItem(0, e.shiftKey ? 5 : 1); }
    else if (e.key === 'Escape') {
      toggleViewMenu(false);
      if (guideDrag) cancelGuideDrag();
      else if (placeKind) setPlaceKind(placeKind);
      else select('page');
    }
  });
}

/* Initial zoom: fit the page into the visible canvas area so a design
   opens at a comfortable size without manual zooming. The whole page
   when that stays readable (>= 50%), otherwise fit to the width; never
   above 100% (natural size is already a good maximum). */
function fitInitialZoom() {
  const wrap = $('canvasWrap');
  const W = PAGE_W(), H = PAGE_H();
  if (!wrap || !(W > 0) || !(H > 0)) return;
  const chrome = 18 + 40; // rulers + canvasHost margins
  const zPage = Math.min((wrap.clientWidth - chrome) / W,
    (wrap.clientHeight - chrome) / H);
  const z = zPage >= 0.5 ? zPage : (wrap.clientWidth - chrome) / W;
  setZoom(Math.min(1, z));
}

async function init() {
  try {
    await loadSchema();
    await loadModel();
    const hasDraft = await restoreDraft(); // unsaved edits survive a reload
    buildBandPalette();
    buildWidgetPalette();
    applyUiSizes();            // restore remembered splitter positions
    refreshAll();
    fitInitialZoom();          // open at a comfortable page size
    await loadLibraryScripts();
    // ?mode=preview deep link: the desktop demo opens the designer this
    // way so "Preview" renders the loaded template and Print stays on the
    // GDI /api/print channel.
    if (new URLSearchParams(location.search).get('mode') === 'preview')
      setMode('preview');
    if (!hasDraft)
      setStatus('Ready. Add a band, place widgets, then Preview.');
  } catch (e) {
    setStatus(String(e.message), true);
  }
}
