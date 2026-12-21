//********************************************************************
// scheda designer: property inspector (with paper size presets),
// data sources / connections / queries panels and side-panel
// resizers (served at /js/panels.js).
//
// Loaded last; bootstraps the app by calling wire(); init(); after
// every shared function from app.js/canvas.js/palette.js is defined.
//********************************************************************
'use strict';
/* ─── paper size presets (F8) ────────────────────────────────────── */
// Standard paper sizes in pt (1mm = 2.8346pt). Each preset carries the
// recommended margins; switching applies one atomic setPageSize op so
// undo/redo is a single step.
const PAPER_PRESETS = {
  'A4': { w: 595, h: 842, ml: 40, mt: 40, mr: 40, mb: 40 },
  'A5': { w: 420, h: 595, ml: 40, mt: 40, mr: 40, mb: 40 },
  'A3': { w: 842, h: 1191, ml: 40, mt: 40, mr: 40, mb: 40 },
  'Letter': { w: 612, h: 792, ml: 40, mt: 40, mr: 40, mb: 40 },
  '80mm receipt': { w: 227, h: 842, ml: 10, mt: 10, mr: 10, mb: 10 },
  '58mm receipt': { w: 164, h: 842, ml: 10, mt: 10, mr: 10, mb: 10 }
};
const PAPER_ORDER = ['A4', 'A5', 'A3', 'Letter', '80mm receipt', '58mm receipt'];
const PAPER_MM = {
  'A4': '210\u00d7297mm', 'A5': '148\u00d7210mm',
  'A3': '297\u00d7420mm', 'Letter': '216\u00d7279mm',
  '80mm receipt': '80\u00d7297mm', '58mm receipt': '58\u00d7297mm'
};

/* ─── engine built-in function library (mirrors src/core/expr.cpp) ── */
// name: [signature, blurb] — used by the condition builder's function
// picker. Keep in sync with k_builtins in expr.cpp.
const BUILTIN_FNS = [
  ['abs(x)', 'Absolute value'],
  ['age(d)', 'Years between a date and today'],
  ['between(x, a, b)', 'True when a <= x <= b'],
  ['ceil(x)', 'Round up to an integer'],
  ['choose(i, a, b, ...)', 'Pick the i-th argument (1-based)'],
  ['clamp(x, a, b)', 'Clamp x into [a, b]'],
  ['coalesce(a, b, ...)', 'First non-empty argument'],
  ['concat(a, b, ...)', 'Concatenate strings'],
  ['contains(s, sub)', 'True when s contains sub'],
  ['date()', 'Current date YYYY-MM-DD'],
  ['dateAdd(d, n, unit)', 'Shift a date by n day/month/year'],
  ['dateDiff(a, b, unit)', 'Difference between two dates'],
  ['day(d)', 'Day of month (1-31)'],
  ['dayName(d)', 'Weekday name (Mon-Sun)'],
  ['dayOfYear(d)', 'Day of year (1-366)'],
  ['daysInMonth(y, m)', 'Days in month of year'],
  ['endsWith(s, suf)', 'True when s ends with suf'],
  ['exp(x)', 'e raised to x'],
  ['floor(x)', 'Round down to an integer'],
  ['formatDate(d, pattern)', 'Format date (yyyy/MM/dd/HH/mm/ss)'],
  ['formatNumber(x, dec)', 'Format a number with fixed decimals'],
  ['hour(d)', 'Hour (0-23)'],
  ['iif(cond, a, b)', 'cond true ? a : b'],
  ['indexOf(s, sub)', '1-based position of sub, 0 if absent'],
  ['inList(x, a, b, ...)', 'True when x equals any argument'],
  ['isLeapYear(y)', 'True for leap years'],
  ['isNull(x)', 'True when x is empty'],
  ['isblank(s)', 'True when s is blank/whitespace'],
  ['isnum(s)', 'True when s parses as a number'],
  ['lastIndexOf(s, sub)', 'Last 1-based position of sub'],
  ['len(s)', 'String length in characters'],
  ['log(x)', 'Natural logarithm'],
  ['log10(x)', 'Base-10 logarithm'],
  ['lower(s)', 'Lower-case a string'],
  ['ltrim(s)', 'Trim leading whitespace'],
  ['max(a, b, ...)', 'Largest argument'],
  ['min(a, b, ...)', 'Smallest argument'],
  ['minute(d)', 'Minute (0-59)'],
  ['mod(a, b)', 'Modulo (sign follows a)'],
  ['month(d)', 'Month (1-12)'],
  ['monthName(d)', 'Month name (Jan-Dec)'],
  ['now()', 'Current date and time'],
  ['nvl(x, d)', 'd when x is empty, else x'],
  ['padLeft(s, w, ch)', 'Left-pad s to width w'],
  ['padRight(s, w, ch)', 'Right-pad s to width w'],
  ['parseDate(s)', 'Parse a date string into a date'],
  ['pi()', '3.14159...'],
  ['pow(x, y)', 'x raised to y'],
  ['quarter(d)', 'Quarter of year (1-4)'],
  ['random()', 'Random number in [0, 1)'],
  ['repeat(s, n)', 'Repeat s n times'],
  ['replace(s, old, new)', 'Replace all occurrences'],
  ['round(x, dec)', 'Round to dec decimals (half away from zero)'],
  ['rtrim(s)', 'Trim trailing whitespace'],
  ['second(d)', 'Second (0-59)'],
  ['sign(x)', '-1 / 0 / +1'],
  ['split(s, sep, i)', 'i-th part of s split on sep'],
  ['sqrt(x)', 'Square root'],
  ['startsWith(s, pre)', 'True when s starts with pre'],
  ['substr(s, i, n)', 'Substring from i (1-based)'],
  ['time()', 'Current time HH:MM:SS'],
  ['toNumber(s)', 'Parse a string into a number'],
  ['today()', 'Current date'],
  ['toString(x)', 'Convert a number to a string'],
  ['trim(s)', 'Trim both ends'],
  ['trunc(x)', 'Truncate toward zero'],
  ['upper(s)', 'Upper-case a string'],
  ['weekNum(d)', 'ISO week number (1-53)'],
  ['weekday(d)', 'Day of week, Monday = 1'],
  ['year(d)', 'Year (4 digits)']
];
async function applyPaperPreset(name) {
  const p = PAPER_PRESETS[name];
  if (!p) return;
  await applyOp({
    op: 'setPageSize', w: p.w, h: p.h,
    ml: p.ml, mt: p.mt, mr: p.mr, mb: p.mb
  }, true);
}
/* Orientation switch (F9): one atomic setPageSize op swapping width and
   height; margins, bands and items stay put. */
async function applyOrientation(landscape) {
  const obj = resolve('page').obj;
  if (!obj) return;
  const already = landscape ? obj.width > obj.height : obj.width < obj.height;
  if (already) return;
  await applyOp({
    op: 'setPageSize', w: obj.height, h: obj.width,
    ml: obj.marginLeft, mt: obj.marginTop,
    mr: obj.marginRight, mb: obj.marginBottom
  }, true);
}

/* ─── property inspector ─────────────────────────────────────────── */
function buildProps() {
  const host = $('props');
  host.innerHTML = '';
  const kind = kindOf(selection);
  const table = schema.props[kind];
  if (!table) { host.innerHTML = '<div class="empty">No properties.</div>'; return; }
  const res = resolve(selection);
  const obj = res ? res.obj : null;

  /* Paper size presets (page only): one atomic op switches width,
     height and the four margins together (undo = one step). */
  if (kind === 'Page') {
    const row = document.createElement('div');
    row.className = 'prow';
    const lab = document.createElement('label');
    lab.textContent = 'Paper size';
    lab.title = 'Standard paper presets (A4/A5/A3/Letter/receipts)';
    row.appendChild(lab);
    const sel = document.createElement('select');
    let current = 'Custom';
    for (const name of PAPER_ORDER) {
      const p = PAPER_PRESETS[name];
      if (obj && obj.width === p.w && obj.height === p.h &&
        obj.marginLeft === p.ml && obj.marginTop === p.mt &&
        obj.marginRight === p.mr && obj.marginBottom === p.mb) {
        current = name;
        break;
      }
    }
    for (const name of PAPER_ORDER) {
      const o = document.createElement('option');
      // Without an explicit value the browser uses the full label as the
      // option value, breaking both the current-preset match below and
      // the onchange key lookup in applyPaperPreset.
      o.value = name;
      o.textContent = name + ' \u00b7 ' + PAPER_MM[name];
      sel.appendChild(o);
    }
    const co = document.createElement('option');
    co.value = 'Custom';
    co.textContent = 'Custom';
    sel.appendChild(co);
    sel.value = current;
    sel.onchange = () => { if (sel.value !== 'Custom') applyPaperPreset(sel.value); };
    row.appendChild(sel);
    host.appendChild(row);

    /* Orientation (portrait/landscape). */
    const orow = document.createElement('div');
    orow.className = 'prow';
    const olab = document.createElement('label');
    olab.textContent = 'Orientation';
    orow.appendChild(olab);
    const osel = document.createElement('select');
    for (const [v, label] of [['portrait', 'Portrait'], ['landscape', 'Landscape']]) {
      const o = document.createElement('option');
      o.value = v;
      o.textContent = label;
      osel.appendChild(o);
    }
    osel.value = obj && obj.width > obj.height ? 'landscape' : 'portrait';
    osel.onchange = () => applyOrientation(osel.value === 'landscape');
    orow.appendChild(osel);
    host.appendChild(orow);
  }

  for (const p of table) {
    const row = document.createElement('div');
    row.className = 'prow';
    const lab = document.createElement('label');
    lab.textContent = p.name;
    lab.title = p.name;
    row.appendChild(lab);
    const val = getProp(obj, p.name);
    let input;
    if (p.type === 'bool') {
      input = document.createElement('input');
      input.type = 'checkbox';
      input.checked = val === 'true' || val === '1';
      input.onchange = () => commitProp(p.name, input.checked ? 'true' : 'false');
    } else if (p.type === 'color') {
      input = document.createElement('input');
      input.type = 'color';
      input.value = /^#[0-9a-fA-F]{6}$/.test(val) ? val : '#000000';
      // The native well fires on every drag of the picker: coalesce.
      input.oninput = () => commitPropLater(p.name, input.value, 200);
      input.onchange = () => { propDiscard(); commitProp(p.name, input.value); };
    } else if (p.type === 'enum' || p.name === 'datasource') {
      input = document.createElement('select');
      let values = p.values || [];
      // The Data band's datasource is chosen from the named data sources
      // (the engine schema types it as `str`, so force a select here).
      if (p.name === 'datasource') {
        const names = Object.keys(dataSources);
        if (names.length) values = names;
      }
      const seen = new Set(values);
      if (val && !seen.has(val)) { const o = document.createElement('option'); o.textContent = val; input.appendChild(o); }
      for (const v of values) {
        const o = document.createElement('option');
        o.textContent = v;
        input.appendChild(o);
      }
      input.value = val;
      input.onchange = () => commitProp(p.name, input.value);
    } else {
      input = document.createElement('input');
      input.type = p.type === 'int' || p.type === 'float' ? 'number' : 'text';
      if (p.type === 'float' || p.type === 'int') input.step = 'any';
      input.value = val;
      // The spinner arrows and typed digits fire only `input`, so without
      // this the field *looked* applied but nothing reached the engine
      // until the input happened to lose focus.
      if (p.type === 'int' || p.type === 'float')
        input.oninput = () => commitPropLater(p.name, input.value, 350);
      input.onkeydown = (e) => {
        if (e.key === 'Enter') {
          propDiscard();
          commitProp(p.name, input.value);
          input.blur();
        }
      };
      input.onblur = () => { propDiscard(); commitProp(p.name, input.value); };
      // Conditional expressions get an fx builder next to the field.
      if (p.name === 'printWhen') {
        const wrap = document.createElement('div');
        wrap.className = 'pxrow';
        const fx = document.createElement('button');
        fx.className = 'fxbtn';
        fx.textContent = 'fx';
        fx.title = 'Build the expression with the condition editor';
        fx.onclick = () => openCondEditor(p.name, input);
        wrap.appendChild(input);
        wrap.appendChild(fx);
        row.appendChild(wrap);
        host.appendChild(row);
        continue;
      }
    }
    row.appendChild(input);
    host.appendChild(row);
  }
}
function commitProp(name, value) {
  value = String(value);
  // An unchanged value is not an edit: it used to cost a round trip, a
  // full model download, a DOM rebuild and - worst - an undo entry, so
  // tabbing through the fields filled the undo stack with no-ops.
  const r = resolve(selection);
  if (r && getProp(r.obj, name) === value) return;
  applyOp({ op: 'setProp', path: selection, name: name, value: value }, true);
}

/* Continuous editors (the colour well, a number spinner) fire on every
   pixel of pointer movement. Those commit the *latest* value only, after
   the input settles, and never while another op is still in flight. */
let pendingProp = null;
let propTimer = null;
function commitPropLater(name, value, delay) {
  pendingProp = { op: 'setProp', path: selection, name: name, value: String(value) };
  if (propTimer !== null) return;
  propTimer = setTimeout(propFlush, delay || 180);
}
function propFlush() {
  propTimer = null;
  if (pendingProp === null) return;
  if (busy) { propTimer = setTimeout(propFlush, 120); return; }
  const body = pendingProp;
  pendingProp = null;
  applyOp(body, true);
}
function propDiscard() {
  pendingProp = null;
  if (propTimer !== null) { clearTimeout(propTimer); propTimer = null; }
}

/* ─── condition builder (fx) ──────────────────────────────────────── */
// Fields offered by the builder: columns of the Data band's datasource.
function condFields() {
  const ds = dataSourceName();
  const text = ds && dataSources[ds] !== undefined ? dataSources[ds] :
    (dataSources[activeSource] || '[]');
  try {
    const arr = JSON.parse(text || '[]');
    if (!Array.isArray(arr) || !arr.length) return [];
    return activeColumns(arr);
  } catch (e) { return []; }
}
/* Quote a value for the expression language: numbers stay bare, strings
   are single-quoted (the engine supports \\ and \' escapes). */
function quoteCond(v) {
  if (/^-?\d+(\.\d+)?$/.test(v)) return v;
  return "'" + v.replace(/\\/g, '\\\\').replace(/'/g, "\\'") + "'";
}
const COND_OPS = [
  ['=', '='], ['<>', '<>'], ['>', '>'], ['>=', '>='], ['<', '<'],
  ['<=', '<='], ['contains', 'contains'], ['starts with', 'startsWith'],
  ['ends with', 'endsWith'], ['is empty', 'is empty']
];
function openCondEditor(propName, input) {
  const fields = condFields();
  if (!fields.length) {
    setStatus('The Data band\'s datasource has no columns yet', true);
    return;
  }
  const overlay = document.createElement('div');
  overlay.className = 'condoverlay';
  const box = document.createElement('div');
  box.className = 'condbox';
  const close = () => overlay.remove();
  overlay.onclick = (e) => { if (e.target === overlay) close(); };

  const title = document.createElement('div');
  title.className = 'condtitle';
  title.textContent = 'Condition builder — ' + propName;
  box.appendChild(title);

  const rowsWrap = document.createElement('div');
  rowsWrap.className = 'condrows';
  const rows = [];   // condition rows: {f, osel, v}
  let lastJoin = 'AND';

  const preview = document.createElement('textarea');
  preview.className = 'condexpr';
  preview.spellcheck = false;
  preview.value = input.value || '';

  // Rebuild the expression from the condition rows (row edits only;
  // manual edits in the preview textarea are left alone).
  const refreshExpr = () => {
    const parts = [];
    for (const e of rows) {
      const op = e.osel.value;
      if (op === 'is empty') {
        parts.push('isNull(' + e.f.value + ')');
        continue;
      }
      const val = e.v.value.trim();
      let cmp;
      if (op === 'contains') cmp = 'contains(' + e.f.value + ', ' + quoteCond(val) + ')';
      else if (op === 'startsWith') cmp = 'startsWith(' + e.f.value + ', ' + quoteCond(val) + ')';
      else if (op === 'endsWith') cmp = 'endsWith(' + e.f.value + ', ' + quoteCond(val) + ')';
      else cmp = e.f.value + ' ' + op + ' ' + quoteCond(val);
      parts.push(cmp);
    }
    const joiner = lastJoin === 'OR' ? ') OR (' : ') AND (';
    preview.value = parts.length > 1 ? '(' + parts.join(joiner) + ')' :
      (parts[0] || '');
  };

  const makeRow = (op) => {
    const r = document.createElement('div');
    r.className = 'condrow';
    const f = document.createElement('select');
    for (const k of fields) {
      const o = document.createElement('option');
      o.textContent = '$D{' + k + '}';
      f.appendChild(o);
    }
    const osel = document.createElement('select');
    for (const [lab, code] of COND_OPS) {
      const o = document.createElement('option');
      o.textContent = lab;
      o.value = code;
      osel.appendChild(o);
    }
    osel.value = op || '>=';
    const v = document.createElement('input');
    v.type = 'text';
    v.placeholder = 'value';
    v.onkeydown = (e) => { if (e.key === 'Enter') ok(); };
    const del = document.createElement('button');
    del.textContent = '\u00d7';
    del.title = 'Remove this condition';
    const entry = { f, osel, v };
    del.onclick = () => {
      const idx = rows.indexOf(entry);
      if (idx >= 0) rows.splice(idx, 1);
      r.remove();
      refreshExpr();
    };
    r.appendChild(f);
    r.appendChild(osel);
    r.appendChild(v);
    r.appendChild(del);
    rows.push(entry);
    rowsWrap.appendChild(r);
    for (const c of [f, osel, v]) c.oninput = refreshExpr;
    return entry;
  };

  const btns = document.createElement('div');
  btns.className = 'condbtns';
  const andB = document.createElement('button');
  andB.textContent = '+ AND';
  andB.title = 'Append a condition joined with AND';
  andB.onclick = () => { lastJoin = 'AND'; makeRow(null); refreshExpr(); };
  const orB = document.createElement('button');
  orB.textContent = '+ OR';
  orB.title = 'Append a condition joined with OR';
  orB.onclick = () => { lastJoin = 'OR'; makeRow(null); refreshExpr(); };
  btns.appendChild(andB);
  btns.appendChild(orB);

  // Built-in function picker: select a signature, insert at the caret.
  const fnWrap = document.createElement('div');
  fnWrap.className = 'condfns';
  const fnSel = document.createElement('select');
  for (const [sig, desc] of BUILTIN_FNS) {
    const o = document.createElement('option');
    o.textContent = sig;
    o.title = desc;
    fnSel.appendChild(o);
  }
  const fnHelp = document.createElement('span');
  fnHelp.className = 'fnhelp';
  fnHelp.textContent = BUILTIN_FNS[0][1];
  fnSel.onchange = () => { fnHelp.textContent = fnSel.selectedOptions[0].title; };
  // User functions parsed out of the global <Script> blocks join the
  // built-in picker so they stay one click away in expressions.
  const userFns = new Set();
  for (const s of scriptList()) {
    const re = /function\s+([A-Za-z_]\w*)\s*\(/g;
    let m;
    while ((m = re.exec(s)) !== null) userFns.add(m[1]);
  }
  if (userFns.size) {
    const g = document.createElement('optgroup');
    g.label = 'User functions';
    for (const fn of userFns) {
      const o = document.createElement('option');
      o.textContent = fn + '(...)';
      o.title = 'Defined in a global <Script> block';
      g.appendChild(o);
    }
    fnSel.appendChild(g);
  }
  const ins = document.createElement('button');
  ins.textContent = 'Insert';
  ins.title = 'Insert the selected function at the caret';
  ins.onclick = () => {
    const sig = fnSel.selectedOptions[0].textContent;
    const caret = preview.selectionStart !== undefined ?
      preview.selectionStart : preview.value.length;
    const end = preview.selectionEnd !== undefined ?
      preview.selectionEnd : caret;
    // Insert with spacing: keep the signature readable when it lands
    // right after another token.
    const before = preview.value.slice(0, caret);
    const after = preview.value.slice(end);
    const lead = !before || /[\s(,]$/.test(before) ? '' : ' ';
    const trail = !after || /^[\s)]/.test(after) ? '' : ' ';
    preview.value = before + lead + sig + trail + after;
    preview.focus();
  };
  fnWrap.appendChild(fnSel);
  fnWrap.appendChild(fnHelp);
  fnWrap.appendChild(ins);

  const plab = document.createElement('div');
  plab.className = 'condplab';
  plab.textContent = 'Expression (editable)';  

  const foot = document.createElement('div');
  foot.className = 'condfoot';
  const ok = () => {
    input.value = preview.value.trim();
    commitProp(propName, input.value);
    close();
  };
  const okB = document.createElement('button');
  okB.className = 'primary';
  okB.textContent = 'OK';
  okB.onclick = ok;
  const cancelB = document.createElement('button');
  cancelB.textContent = 'Cancel';
  cancelB.onclick = close;
  foot.appendChild(cancelB);
  foot.appendChild(okB);

  box.appendChild(rowsWrap);
  box.appendChild(btns);
  box.appendChild(fnWrap);
  box.appendChild(plab);
  box.appendChild(preview);
  box.appendChild(foot);
  overlay.appendChild(box);
  document.body.appendChild(overlay);

  // Seed the rows by re-parsing a simple existing expression: one
  // condition per clause, AND/OR preserved.
  const seed = input.value || '';
  if (seed) {
    let m = /\$D\{([^}]+)\}\s*(>=|<=|<>|=|>|<)\s*(-?\d+(\.\d+)?|'[^']*')/.exec(seed);
    if (m) {
      const row = makeRow(m[2]);
      row.f.value = '$D{' + m[1] + '}';
      let v = m[3];
      if (v[0] === "'") v = v.slice(1, -1).replace(/\\'/g, "'");
      row.v.value = v;
    }
    if (!rows.length) makeRow(null);
  } else {
    makeRow(null);
    refreshExpr();
  }
  preview.focus();
}

/* ─── data source panel ──────────────────────────────────────────── */
function firstDataBand() {
  for (let i = 0; i < model.page.bands.length; i++) {
    const b = model.page.bands[i];
    if (b.type === 'Data') return b;
  }
  return null;
}
function dataSourceName() {
  const b = firstDataBand();
  return b && b.props && b.props.datasource ? b.props.datasource : '';
}
function addSource() {
  const name = prompt('Data source name:', 'people');
  if (!name) return;
  if (dataSources[name] !== undefined) { setStatus('Source "' + name + '" exists', true); return; }
  dataSources[name] = '[]';
  activeSource = name;
  $('dataText').value = '[]';
  refreshDataPanel();
  setStatus('Added source "' + name + '"');
}
function deleteSource(name) {
  if (name === 'rows' && Object.keys(dataSources).length === 1) {
    setStatus('Keep at least one data source', true); return;
  }
  delete dataSources[name];
  if (activeSource === name) {
    activeSource = Object.keys(dataSources)[0] || 'rows';
    $('dataText').value = dataSources[activeSource] || '';
  }
  refreshDataPanel();
  schedulePreview();
}
/* ─── data grid / summary / error bar (A1-A4) ───────────────────── */
/* Parsed-data memo. One refresh pass calls parseActiveData() from four
   different panels (chips, summary, grid, error bar); with a few thousand
   rows that was four full JSON.parse calls per keystroke in the data
   editor. Keyed on (source, exact text), so an edit invalidates it. */
let dataParseCache = { key: null, text: null, rows: null, error: null };
function parseActiveData() {
  const text = (dataSources && dataSources[activeSource]) || '[]';
  if (dataParseCache.key === activeSource && dataParseCache.text === text)
    return { rows: dataParseCache.rows, error: dataParseCache.error };
  let rows = null;
  let error = null;
  try {
    const arr = JSON.parse(text);
    rows = Array.isArray(arr) ? arr : [];
  } catch (e) {
    error = localJsonError(String(e.message || e));
  }
  dataParseCache = { key: activeSource, text: text, rows: rows, error: error };
  return { rows, error };
}
/* Normalise a browser JSON.parse message into "msg (line L, column C)".
   Firefox reports "at line L column C"; old Chrome "at position N"; new
   Chrome/V8 drops both and quotes the text right after the offending
   token, so locate that fragment in the source. */
function localJsonError(msg) {
  const lc = /line (\d+) column (\d+)/.exec(msg);
  if (lc) return 'JSON parse error (line ' + lc[1] + ', column ' + lc[2] + ')';
  const text = dataSources[activeSource] || '';
  const pm = /position (\d+)/.exec(msg);
  if (pm) {
    let line = 1;
    let col = 1;
    for (let i = 0; i < +pm[1] && i < text.length; i++) {
      if (text[i] === '\n') { line++; col = 1; } else col++;
    }
    return 'JSON parse error (line ' + line + ', column ' + col + ')';
  }
  // V8: `Unexpected token ']', ..."ount": 1},]" is not valid JSON` — the
  // quoted tail fragment starts right after the offending token.
  const frag = /"([^"]*)" is not valid JSON/.exec(msg);
  if (frag) {
    const idx = text.indexOf(frag[1]);
    if (idx >= 0) {
      let line = 1;
      let col = 1;
      for (let i = 0; i < idx && i < text.length; i++) {
        if (text[i] === '\n') { line++; col = 1; } else col++;
      }
      return 'JSON parse error (line ' + line + ', column ' + col + ')';
    }
  }
  return 'JSON parse error: ' + msg;
}
/* Classify a column across all rows: 'num' (all numeric), 'str' (all
   strings), 'bool' (all booleans), 'mix' otherwise. */
let kindCache = new Map();
function columnKind(rows, key) {
  const hit = kindCache.get(key);
  if (hit !== undefined && hit.rows === rows) return hit.kind;
  let sawNum = 0;
  let sawStr = 0;
  let sawBool = 0;
  let sawNull = 0;
  for (const r of rows) {
    const v = r[key];
    if (v === null || v === undefined) { sawNull++; continue; }
    const t = typeof v;
    if (t === 'number') sawNum++;
    else if (t === 'boolean') sawBool++;
    else sawStr++;
  }
  const kinds = [sawNum, sawStr, sawBool].filter((n) => n > 0).length;
  let kind = 'str';
  if (kinds === 0) kind = sawNull ? 'null' : 'empty';
  else if (kinds > 1) kind = 'mix';
  else if (sawNum) kind = 'num';
  else if (sawBool) kind = 'bool';
  kindCache.set(key, { rows: rows, kind: kind });
  return kind;
}
/* Numeric column summary (min / max / avg) over up to all rows. */
function numericSummary(rows, key) {
  let min = Infinity;
  let max = -Infinity;
  let sum = 0;
  let n = 0;
  for (const r of rows) {
    const v = r[key];
    if (typeof v !== 'number' || !isFinite(v)) continue;
    if (v < min) min = v;
    if (v > max) max = v;
    sum += v;
    n++;
  }
  if (!n) return '';
  const avg = sum / n;
  const f = (x) => String(Math.round(x * 1000) / 1000);
  return 'min ' + f(min) + ' \u00b7 max ' + f(max) + ' \u00b7 avg ' + f(avg);
}
/* Column list of the active source (also used by the field chips). */
/* Column scans walk every row, so they are memoised on the parsed row
   array itself: a new parse produces a new object identity and invalidates
   both caches at once. */
let colCache = { rows: null, keys: null };
function activeColumns(rows) {
  if (!Array.isArray(rows)) return [];
  if (colCache.rows === rows && colCache.keys !== null) return colCache.keys;
  const keys = [];
  const seen = new Set();
  for (const r of rows) {
    for (const k of Object.keys(r)) {
      if (!seen.has(k)) { seen.add(k); keys.push(k); }
    }
  }
  colCache = { rows: rows, keys: keys };
  return keys;
}
function refreshDataSummary() {
  const host = $('dsSummary');
  const { rows, error } = parseActiveData();
  // The panel used to be rebuilt on every model edit even though the data
  // rarely changes; the per-column scan below is O(rows * cols).
  if (!error && summaryRows === rows) return;
  summaryRows = error ? null : rows;
  host.innerHTML = '';
  if (error) {
    host.innerHTML = '';
    return;
  }
  const keys = activeColumns(rows);
  const info = document.createElement('span');
  info.className = 'dscount';
  info.textContent = rows.length + ' row' + (rows.length === 1 ? '' : 's') +
    ' \u00d7 ' + keys.length + ' col' + (keys.length === 1 ? '' : 's');
  host.appendChild(info);
  if (!keys.length) return;
  for (const k of keys) {
    const kind = columnKind(rows, k);
    const b = document.createElement('span');
    b.className = 'typebadge ' + kind;
    b.textContent = k + ': ' + kind;
    const num = kind === 'num' ? numericSummary(rows, k) : '';
    if (num) b.title = k + ' \u00b7 ' + num;
    host.appendChild(b);
  }
}
let summaryRows = null;
let gridRows = null;
let chipRows = null;
function refreshDataGrid() {
  const host = $('dsGridHost');
  const { rows, error } = parseActiveData();
  if (!error && gridRows === rows) return; // unchanged data: keep the table
  gridRows = error ? null : rows;
  host.innerHTML = '';
  if (error || rows.length === 0) return;
  const keys = activeColumns(rows);
  const cap = rows.length > 100
    ? ' (' + rows.length + ' rows, showing 100)' : '';
  const table = document.createElement('table');
  table.className = 'dsgridtable';
  const thead = document.createElement('thead');
  const hr = document.createElement('tr');
  const idxh = document.createElement('th');
  idxh.textContent = '#';
  idxh.className = 'idx';
  hr.appendChild(idxh);
  for (const k of keys) {
    const th = document.createElement('th');
    th.textContent = k;
    th.title = 'Click any cell to insert $D{' + k + '}';
    hr.appendChild(th);
  }
  thead.appendChild(hr);
  table.appendChild(thead);
  const tbody = document.createElement('tbody');
  const n = Math.min(rows.length, 100);
  for (let i = 0; i < n; i++) {
    const tr = document.createElement('tr');
    const td = document.createElement('td');
    td.className = 'idx';
    td.textContent = String(i + 1);
    tr.appendChild(td);
    for (const k of keys) {
      const v = rows[i][k];
      const c = document.createElement('td');
      const kind = typeof v === 'number' ? 'num' :
        (typeof v === 'boolean' ? 'bool' :
          (v === null || v === undefined ? 'null' : 'str'));
      c.className = 'cell-' + kind;
      c.textContent = v === null || v === undefined ? '' : String(v);
      c.title = 'Insert $D{' + k + '} into the selected Text';
      c.onclick = () => insertField(k);
      tr.appendChild(c);
    }
    tbody.appendChild(tr);
  }
  table.appendChild(tbody);
  const note = document.createElement('div');
  note.className = 'dsgridnote';
  note.textContent = 'Cell click inserts $D{field}' + cap;
  host.appendChild(table);
  host.appendChild(note);
}
function refreshDsError() {
  const bar = $('dsError');
  const { error } = parseActiveData();
  if (error) {
    bar.style.display = '';
    bar.textContent = error;
    return;
  }
  bar.style.display = 'none';
  bar.textContent = '';
}
function setDsView(view) {
  const grid = view === 'grid';
  $('dsGridBtn').className = 'dsview' + (grid ? ' active' : '');
  $('dsTextBtn').className = 'dsview' + (grid ? '' : ' active');
  $('dsGridHost').style.display = grid ? '' : 'none';
  $('dataText').style.display = grid ? 'none' : '';
}
/* Field chips extracted from the active source (inserts $D{} into a Text). */
function refreshFieldChips() {
  const chips = $('fieldChips');
  const { rows, error } = parseActiveData();
  if (!error && chipRows === rows) return; // same columns as last time
  chipRows = error ? null : rows;
  chips.innerHTML = '';
  if (error) return;
  const keys = activeColumns(rows);
  for (const k of keys) {
    const kind = columnKind(rows, k);
    const c = document.createElement('span');
    c.className = 'chip chip-' + kind;
    c.textContent = '$D{' + k + '}';
    c.title = 'Insert into the selected Text item';
    c.onclick = () => insertField(k);
    chips.appendChild(c);
  }
}
function insertField(field) {
  const r = resolve(selection);
  if (!r || r.type !== 'item' || r.obj.kind !== 'Text') {
    setStatus('Select a Text item first', true);
    return;
  }
  const cur = getProp(r.obj, 'content');
  commitProp('content', cur + '$D{' + field + '}');
}

/* ─── connections & queries editing ─────────────────────────────── */
function cfRow(label, input) {
  const row = document.createElement('div');
  row.className = 'cfrow';
  const l = document.createElement('label');
  l.textContent = label;
  row.appendChild(l);
  row.appendChild(input);
  return row;
}
function connList() { return (model.connections || []); }
function queryList() { return (model.queries || []); }
function addConnection() {
  const name = prompt('Connection name:', 'db1');
  if (!name) return;
  if (connList().some(c => c.name === name)) {
    setStatus('Connection "' + name + '" exists', true); return;
  }
  applyOp({
    op: 'setConnection',
    value: JSON.stringify({
      name: name, driver: 'sqlite', path: '',
      host: '', port: 0, user: '', password: '',
      database: ''
    })
  }, true)
    .then(() => { connSel = name; refreshDataPanel(); });
}
function addQuery() {
  const name = prompt('Query name:', 'q1');
  if (!name) return;
  if (queryList().some(q => q.name === name)) {
    setStatus('Query "' + name + '" exists', true); return;
  }
  // A query must reference an existing connection; default to the first.
  const firstConn = connList()[0];
  if (!firstConn) {
    setStatus('Add a connection first', true);
    return;
  }
  applyOp({
    op: 'setQuery',
    value: JSON.stringify({
      name: name, connection: firstConn.name,
      sql: 'select * from t'
    })
  }, true)
    .then(() => { querySel = name; refreshDataPanel(); });
}
function refreshConnPanel() {
  const list = $('connList');
  list.innerHTML = '';
  for (const c of connList()) {
    const s = document.createElement('span');
    s.className = 'dschip' + (connSel === c.name ? ' active' : '');
    s.textContent = c.name + ' (' + c.driver + ')';
    s.title = 'Edit connection "' + c.name + '"';
    s.onclick = () => { connSel = c.name; querySel = null; refreshDataPanel(); };
    list.appendChild(s);
  }
  const add = document.createElement('span');
  add.className = 'dschip add';
  add.textContent = '+ Add';
  add.onclick = addConnection;
  list.appendChild(add);

  const form = $('connForm');
  form.innerHTML = '';
  const cur = connList().find(c => c.name === connSel) || null;
  if (!cur) {
    if (connList().length) form.innerHTML = '<div class="empty">Select a connection to edit</div>';
    return;
  }
  const defs = [['name', 'Name'], ['driver', 'Driver'], ['path', 'Path'],
  ['host', 'Host'], ['port', 'Port'], ['user', 'User'],
  ['password', 'Password'], ['database', 'Database']];
  for (const [f, lab] of defs) {
    let input;
    if (f === 'driver') {
      input = document.createElement('select');
      for (const d of ['sqlite', 'mariadb', 'mysql', 'postgresql']) {
        const o = document.createElement('option');
        o.textContent = d;
        input.appendChild(o);
      }
      input.value = cur.driver || 'sqlite';
    } else {
      input = document.createElement('input');
      input.type = f === 'port' ? 'number' : 'text';
      input.value = cur[f] !== undefined && cur[f] !== null ? cur[f] : '';
    }
    // Edits are buffered in the form; Apply commits them all at once.
    input.dataset.field = f;
    form.appendChild(cfRow(lab, input));
  }
  const btns = document.createElement('div');
  btns.className = 'cfbtns';
  const apply = document.createElement('button');
  apply.textContent = 'Apply';
  apply.title = 'Save all edits of this connection';
  apply.onclick = applyConnectionForm;
  btns.appendChild(apply);
  const del = document.createElement('button');
  del.textContent = 'Delete';
  del.onclick = () => {
    applyOp({ op: 'removeConnection', name: cur.name }, true)
      .then(() => { connSel = null; refreshDataPanel(); });
  };
  btns.appendChild(del);
  form.appendChild(btns);
}
function applyConnectionForm() {
  const cur = connList().find(c => c.name === connSel) || null;
  if (!cur) return;
  const next = { ...cur };
  let changed = false;
  for (const el of $('connForm').querySelectorAll('input,select')) {
    const f = el.dataset.field;
    if (!f) continue;
    const v = f === 'port' ? Number(el.value) : String(el.value);
    if (v !== next[f]) { next[f] = v; changed = true; }
  }
  if (!changed) { setStatus('Connection unchanged'); return; }
  // Engine forbids an empty name; refresh snaps the form back on error.
  applyOp({ op: 'setConnection', value: JSON.stringify(next) }, true)
    .then((out) => {
      if (!out) refreshDataPanel();
      else setStatus('Connection "' + next.name + '" saved');
    });
}
function refreshQueryPanel() {
  const list = $('queryList');
  list.innerHTML = '';
  for (const q of queryList()) {
    const s = document.createElement('span');
    s.className = 'dschip' + (querySel === q.name ? ' active' : '');
    s.textContent = q.name;
    s.title = 'Edit query "' + q.name + '"';
    s.onclick = () => { querySel = q.name; connSel = null; refreshDataPanel(); };
    list.appendChild(s);
  }
  const add = document.createElement('span');
  add.className = 'dschip add';
  add.textContent = '+ Add';
  add.onclick = addQuery;
  list.appendChild(add);

  const form = $('queryForm');
  form.innerHTML = '';
  const cur = queryList().find(q => q.name === querySel) || null;
  if (!cur) {
    if (queryList().length) form.innerHTML = '<div class="empty">Select a query to edit</div>';
    return;
  }
  const ni = document.createElement('input');
  ni.value = cur.name || '';
  ni.dataset.field = 'name';
  form.appendChild(cfRow('Name', ni));
  const cs = document.createElement('select');
  for (const c of connList()) {
    const o = document.createElement('option');
    o.textContent = c.name;
    cs.appendChild(o);
  }
  if (cur.connection && !connList().some(c => c.name === cur.connection)) {
    const o = document.createElement('option');
    o.textContent = cur.connection;
    cs.appendChild(o);
  }
  cs.value = cur.connection || '';
  cs.dataset.field = 'connection';
  form.appendChild(cfRow('Connection', cs));
  const sq = document.createElement('textarea');
  sq.value = cur.sql || '';
  sq.dataset.field = 'sql';
  form.appendChild(cfRow('SQL', sq));
  const btns = document.createElement('div');
  btns.className = 'cfbtns';
  const apply = document.createElement('button');
  apply.textContent = 'Apply';
  apply.title = 'Save all edits of this query';
  apply.onclick = applyQueryForm;
  btns.appendChild(apply);
  const del = document.createElement('button');
  del.textContent = 'Delete';
  del.onclick = () => {
    applyOp({ op: 'removeQuery', name: cur.name }, true)
      .then(() => { querySel = null; refreshDataPanel(); });
  };
  btns.appendChild(del);
  form.appendChild(btns);
}
function applyQueryForm() {
  const cur = queryList().find(q => q.name === querySel) || null;
  if (!cur) return;
  const next = { ...cur };
  let changed = false;
  for (const el of $('queryForm').querySelectorAll('input,select,textarea')) {
    const f = el.dataset.field;
    if (!f) continue;
    const v = String(el.value);
    if (v !== next[f]) { next[f] = v; changed = true; }
  }
  if (!changed) { setStatus('Query unchanged'); return; }
  // Engine forbids an empty name; refresh snaps the form back on error.
  applyOp({ op: 'setQuery', value: JSON.stringify(next) }, true)
    .then((out) => {
      if (!out) refreshDataPanel();
      else setStatus('Query "' + next.name + '" saved');
    });
}

/* ─── global scripts editing (report + shared library) ──────────── */
let libScripts = [];        // shared library scripts (server authority)
let libIdx = 0;             // library block shown in the editor
let scriptView = 'report';  // 'report' | 'library'

function scriptList() { return (model.scripts || []); }
/// Scripts of the active editor view (report blocks or library blocks).
function viewScripts() {
  return scriptView === 'library' ? libScripts : scriptList();
}
/// Index of the block shown in the active view.
function viewIdx() { return scriptView === 'library' ? libIdx : scriptIdx; }
function showScriptError(msg) {
  const bar = $('scriptError');
  if (msg && /script/i.test(msg)) {
    bar.style.display = '';
    bar.textContent = msg;
  } else {
    bar.style.display = 'none';
    bar.textContent = '';
  }
}

/* Shared function library (server-persisted functions.json): the
   render/export endpoints execute it before every template, so library
   functions work in all reports without being copied into them. */
async function loadLibraryScripts() {
  try {
    const res = await fetch('/api/functions');
    const out = await res.json();
    if (out.ok && Array.isArray(out.scripts)) libScripts = out.scripts;
  } catch (e) { /* library is optional; keep the last known list */ }
  refreshScriptPanel();
  refreshFnOverview();
}
/// Edit one library block via /api/functions ({index, text} contract,
/// same as the setScripts op). Returns the fresh list or null.
async function editLibraryBlock(index, text) {
  try {
    const res = await fetch('/api/functions', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ index: index, text: text })
    });
    const out = await res.json();
    if (!out.ok) throw new Error(out.error || 'setFunctions failed');
    libScripts = out.scripts || [];
    refreshFnOverview();
    return libScripts;
  } catch (e) { setStatus(String(e.message), true); return null; }
}
/// Replace the whole library (used by the delete-block path).
async function replaceLibrary(list) {
  try {
    const res = await fetch('/api/functions', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ scripts: list })
    });
    const out = await res.json();
    if (!out.ok) throw new Error(out.error || 'setFunctions failed');
    libScripts = out.scripts || [];
    refreshFnOverview();
    return libScripts;
  } catch (e) { setStatus(String(e.message), true); return null; }
}

function refreshScriptPanel() {
  const scripts = viewScripts();
  let idx = viewIdx();
  if (idx >= scripts.length) idx = Math.max(0, scripts.length - 1);
  if (scriptView === 'library') libIdx = idx; else scriptIdx = idx;
  $('scriptLabel').textContent =
    (scripts.length ? String(idx + 1) : '0') + ' / ' + scripts.length;
  $('scriptText').value = scripts.length ? scripts[idx] : '';
  $('scriptText').disabled = !scripts.length;
  $('scriptSaveBtn').disabled = !scripts.length;
  $('scriptDelBtn').disabled = !scripts.length;
  $('copyToReportBtn').disabled =
    scriptView !== 'library' || !scripts.length;
  $('copyToLibBtn').disabled =
    scriptView !== 'report' || !scripts.length;
  scriptDirty = false;
  showScriptError('');
  refreshFnCount();
}
async function saveScript(after) {
  const scripts = viewScripts();
  if (!scripts.length) { if (after) after(); return; }
  if (!scriptDirty) { if (after) after(); return; }
  const text = $('scriptText').value;
  scriptDirty = false;
  let ok = true;
  if (scriptView === 'library')
    ok = await editLibraryBlock(viewIdx() + 1, text) !== null;
  else
    ok = !!(await applyOp(
      { op: 'setScripts', index: scriptIdx + 1, text: text }, true));
  if (!ok) refreshScriptPanel();
  if (after) after();
}
function scriptNav(delta) {
  const n = viewScripts().length;
  if (!n) return;
  const go = () => {
    const idx = (viewIdx() + delta + n) % n;
    if (scriptView === 'library') libIdx = idx; else scriptIdx = idx;
    refreshScriptPanel();
  };
  if (scriptDirty) saveScript(go); else go();
}
async function addScript() {
  let ok = true;
  if (scriptView === 'library')
    ok = await editLibraryBlock(libScripts.length + 1, '') !== null;
  else
    ok = !!(await applyOp(
      { op: 'setScripts', index: scriptList().length + 1, text: '' }, true));
  if (!ok) return;
  if (scriptView === 'library') libIdx = libScripts.length - 1;
  else scriptIdx = scriptList().length - 1;
  refreshScriptPanel();
}
async function deleteScript() {
  const scripts = viewScripts();
  if (!scripts.length) return;
  const idx = viewIdx();
  const list = scripts.filter((_, i) => i !== idx);
  scriptDirty = false;
  let ok = true;
  if (scriptView === 'library')
    ok = await replaceLibrary(list) !== null;
  else
    ok = !!(await applyOp({ op: 'setScripts', scripts: list }, true));
  if (!ok) { refreshScriptPanel(); return; }
  const next = Math.min(idx, Math.max(0, viewScripts().length - 1));
  if (scriptView === 'library') libIdx = next; else scriptIdx = next;
  refreshScriptPanel();
}
function setScriptView(v) {
  if (v === scriptView) return;
  const go = () => {
    scriptView = v;
    $('stabReport').classList.toggle('active', v === 'report');
    $('stabLibrary').classList.toggle('active', v === 'library');
    refreshScriptPanel();
  };
  if (scriptDirty) saveScript(go); else go();
}
/* Copy the current editor block to the other side: the report stays
   self-contained when exported (library -> report), and reusable helpers
   move the other way (report -> library). */
async function copyToReport() {
  const text = $('scriptText').value;
  if (!text) return;
  const out = await applyOp(
    { op: 'setScripts', index: scriptList().length + 1, text: text }, true);
  if (out) setStatus('Library block copied to report');
}
async function copyToLibrary() {
  const text = $('scriptText').value;
  if (!text) return;
  if (await editLibraryBlock(libScripts.length + 1, text))
    setStatus('Report block copied to library');
}

/* ─── function overview (library / report / builtin) ─────────────── */
/// Function names defined by a list of script texts, in order, unique.
function fnNamesOf(scripts) {
  const out = [];
  const seen = new Set();
  for (const s of scripts || []) {
    const re = /function\s+([A-Za-z_]\w*)\s*\(/g;
    let m;
    while ((m = re.exec(s)) !== null) {
      if (!seen.has(m[1])) { seen.add(m[1]); out.push(m[1]); }
    }
  }
  return out;
}
function refreshFnCount() {
  const lib = fnNamesOf(libScripts).length;
  const rpt = fnNamesOf(model ? model.scripts : null).length;
  $('fnCount').textContent =
    'Lib ' + lib + ' · Rpt ' + rpt + ' · Btn ' + BUILTIN_FNS.length;
}
function refreshFnOverview() {
  refreshFnCount();
  const host = $('fnList');
  if (!host) return;
  host.innerHTML = '';
  const addGroup = (title, entries, builtin) => {
    const g = document.createElement('div');
    g.className = 'fngroup';
    const t = document.createElement('div');
    t.className = 'fngtitle';
    t.textContent = title;
    g.appendChild(t);
    if (!entries.length) {
      const e = document.createElement('span');
      e.className = 'fnempty';
      e.textContent = 'none';
      g.appendChild(e);
    }
    for (const en of entries) {
      const sig = builtin ? en[0] : en + '()';
      const desc = builtin ? en[1] : 'Insert ' + sig + ' at the cursor';
      const c = document.createElement('span');
      c.className = 'fnchip' + (builtin ? ' builtin' : '');
      c.textContent = builtin ? en[0] : en;
      c.title = desc;
      c.onclick = () => insertFn(sig);
      g.appendChild(c);
    }
    host.appendChild(g);
  };
  addGroup('Library functions', fnNamesOf(libScripts), false);
  addGroup('Report functions',
    fnNamesOf(model ? model.scripts : null), false);
  addGroup('Builtin functions (' + BUILTIN_FNS.length + ')',
    BUILTIN_FNS, true);
}
/// Insert a call signature at the textarea cursor (clicking a chip).
function insertFn(sig) {
  const ta = $('scriptText');
  if (ta.disabled) {
    setStatus('Add a script block first', true);
    return;
  }
  const s = ta.selectionStart ?? ta.value.length;
  const e = ta.selectionEnd ?? ta.value.length;
  const before = ta.value.slice(0, s);
  const after = ta.value.slice(e);
  // Spacing like the fx builder's Insert: keep the signature readable
  // when it lands right after another token.
  const lead = !before || /[\s(,]$/.test(before) ? '' : ' ';
  const trail = !after || /^[\s)]/.test(after) ? '' : ' ';
  ta.value = before + lead + sig + trail + after;
  ta.selectionStart = ta.selectionEnd = s + lead.length + sig.length;
  scriptDirty = true;
  // Focus without scrolling: the panel would otherwise jump back to the
  // textarea and hide the function list the user is reading.
  ta.focus({ preventScroll: true });
}

/* ─── right panel tabs (Data sources / Connections / Queries) ────── */
function showDataTab(tab) {
  $('paneSources').style.display = tab === 'sources' ? '' : 'none';
  $('paneConnections').style.display = tab === 'connections' ? '' : 'none';
  $('paneQueries').style.display = tab === 'queries' ? '' : 'none';
  $('dtabSources').classList.toggle('active', tab === 'sources');
  $('dtabConnections').classList.toggle('active', tab === 'connections');
  $('dtabQueries').classList.toggle('active', tab === 'queries');
}
function refreshDataPanel() {
  const list = $('dsList');
  list.innerHTML = '';
  for (const name of Object.keys(dataSources)) {
    const c = document.createElement('span');
    c.className = 'dschip' + (name === activeSource ? ' active' : '');
    c.textContent = name;
    c.title = 'Edit source "' + name + '"';
    c.onclick = () => {
      activeSource = name;
      $('dataText').value = dataSources[name] || '';
      refreshDataPanel();
    };
    const x = document.createElement('span');
    x.className = 'dsdel';
    x.textContent = '\u00d7';
    x.title = 'Delete source "' + name + '"';
    x.onclick = (ev) => { ev.stopPropagation(); deleteSource(name); };
    c.appendChild(x);
    list.appendChild(c);
  }
  const add = document.createElement('span');
  add.className = 'dschip add';
  add.textContent = '+ Add';
  add.onclick = addSource;
  list.appendChild(add);
  refreshFieldChips();
  refreshDataSummary();
  refreshDataGrid();
  refreshDsError();
  refreshConnPanel();
  refreshQueryPanel();
  refreshScriptPanel();
  refreshFnOverview();
}

/* ─── layout memory (localStorage, best-effort) ──────────────────── */
// Splitter positions survive a reload: left/right column widths and the
// three row-splitter heights are saved on mouseup and re-applied at
// startup before the first paint. Corrupt or absent data falls back to
// the CSS defaults.
const UI_KEY = 'scheda:ui';
function loadUi() {
  try { return JSON.parse(localStorage.getItem(UI_KEY)) || {}; }
  catch (e) { return {}; }
}
function saveUi(patch) {
  try {
    localStorage.setItem(UI_KEY, JSON.stringify({ ...loadUi(), ...patch }));
  } catch (e) { /* layout memory is best-effort */ }
}
function applyUiSizes() {
  const ui = loadUi();
  const grid = document.querySelector('main');
  if (ui.left || ui.right) {
    const sides = currentSideWidths();
    grid.style.gridTemplateColumns =
      Math.max(150, Math.min(500, ui.left || sides.left)) +
      'px 5px 1fr 5px ' +
      Math.max(180, Math.min(560, ui.right || sides.right)) + 'px';
  }
  for (const [key, paneId] of [
    ['leftH', 'objectsPane'], ['rightH', 'propsPanel'], ['dataH', 'dtabPane']
  ]) {
    const h = ui[key];
    if (h) {
      const pane = $(paneId);
      if (pane) pane.style.flex = '0 0 ' + h + 'px';
    }
  }
}

/* ─── drag-to-resize side panels ────────────────────────────────── */
function currentSideWidths() {
  const cols = getComputedStyle(document.querySelector('main'))
    .gridTemplateColumns.split(' ');
  return { left: parseFloat(cols[0]) || 230, right: parseFloat(cols[4]) || 280 };
}
function wireResizer(id, side) {
  const r = $(id);
  r.addEventListener('mousedown', (e) => {
    e.preventDefault();
    invalidateCanvasBox(); // the canvas shifts as the columns resize
    const grid = document.querySelector('main');
    const sides = currentSideWidths();
    let lastW = side === 'left' ? sides.left : sides.right;
    r.classList.add('dragging');
    document.body.style.cursor = 'col-resize';
    document.body.style.userSelect = 'none';
    // A full-screen shield keeps mousemove alive even over the preview
    // iframe, which would otherwise swallow the events.
    const shield = document.createElement('div');
    shield.style.cssText =
      'position:fixed;inset:0;z-index:999;cursor:col-resize;';
    document.body.appendChild(shield);
    const move = (ev) => {
      const rect = grid.getBoundingClientRect();
      if (side === 'left') {
        lastW = Math.max(150, Math.min(500, ev.clientX - rect.left));
        grid.style.gridTemplateColumns =
          lastW + 'px 5px 1fr 5px ' + sides.right + 'px';
      } else {
        lastW = Math.max(180, Math.min(560, rect.right - ev.clientX));
        grid.style.gridTemplateColumns =
          sides.left + 'px 5px 1fr 5px ' + lastW + 'px';
      }
    };
    const up = () => {
      document.removeEventListener('mousemove', move);
      document.removeEventListener('mouseup', up);
      document.body.style.cursor = '';
      document.body.style.userSelect = '';
      r.classList.remove('dragging');
      shield.remove();
      saveUi({ [side]: Math.round(lastW) });
    };
    document.addEventListener('mousemove', move);
    document.addEventListener('mouseup', up);
  });
}

/* ─── drag-to-resize horizontal (row) splitters ──────────────────── */
function wireHResizer(id, paneId, uiKey) {
  const r = $(id);
  r.addEventListener('mousedown', (e) => {
    e.preventDefault();
    invalidateCanvasBox(); // the centre column shifts with the pane height
    const pane = $(paneId);
    const startY = e.clientY;
    const startH = pane.getBoundingClientRect().height;
    const parentH = pane.parentElement.getBoundingClientRect().height;
    r.classList.add('dragging');
    document.body.style.cursor = 'row-resize';
    document.body.style.userSelect = 'none';
    const shield = document.createElement('div');
    shield.style.cssText =
      'position:fixed;inset:0;z-index:999;cursor:row-resize;';
    document.body.appendChild(shield);
    const move = (ev) => {
      const h = Math.max(36, Math.min(parentH - 60,
        startH + (ev.clientY - startY)));
      pane.style.flex = '0 0 ' + h + 'px';
    };
    const up = () => {
      document.removeEventListener('mousemove', move);
      document.removeEventListener('mouseup', up);
      document.body.style.cursor = '';
      document.body.style.userSelect = '';
      r.classList.remove('dragging');
      shield.remove();
      if (uiKey)
        saveUi({ [uiKey]: Math.round(pane.getBoundingClientRect().height) });
    };
    document.addEventListener('mousemove', move);
    document.addEventListener('mouseup', up);
  });
}

/* ─── bootstrap ──────────────────────────────────────────────────── */
wire();
init();
