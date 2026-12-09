// SPDX-License-Identifier: GPL-3.0-or-later
// csolve web UI. Talks to the C++ server over /api/* and renders Plotly charts.
// The parameters form is reactive (show/hide/disable) like the Dear ImGui app:
// it is rebuilt from a client-side model whenever a controlling field changes.

'use strict';

const $ = (s, r = document) => r.querySelector(s);

let ST = null;        // last /api/state snapshot
let FORM = null;      // editable model: { args, demo, batchMode, batchReport, batchReportOdt }
let MEAS = null;      // structured measurement model (JSON tab)
let BATCH = null;     // structured batch model (Batch-file tab)
let JSON_RAW = false; // "Текстовый режим" for the JSON tab
let BATCH_RAW = false;// "Текстовый режим" for the batch tab
let logSeq = 0;
let wasRunning = false;
let lastStatusText = null; // for detecting a finished run (see updateStatus)
let currentTab = 'dist';

// Result tabs (they all read /api/result/*), and the editor tabs a finished
// run must not pull the user out of.
const RESULT_TABS = ['dist', 'coef', 'moments', 'depol', 'spectra', 'ensemble',
  'diag', 'batch'];
const EDITOR_TABS = ['json', 'batchfile'];

const TOG = {
  distLogY: false, showBest: true, maxBest: 20,
  coefLogY: true,
  diagCond: true, diagM: 0,
  ensSel: 0,
  batchSel: 0, batchLogY: false, batchCoefLogY: true, batchShowBest: true,
};

// ---- tiny fetch helpers -------------------------------------------------
async function api(path, opt) {
  const r = await fetch(path, opt);
  const txt = await r.text();
  let j = null;
  try { j = JSON.parse(txt); } catch (e) { /* not JSON */ }
  if (!r.ok) throw new Error((j && j.error) || txt || r.statusText);
  return j;
}
const get = (p) => api(p);
const postJ = (p, body) => api(p, {
  method: 'POST', headers: { 'Content-Type': 'application/json' },
  body: JSON.stringify(body),
});
const postT = (p, text) => api(p, {
  method: 'POST', headers: { 'Content-Type': 'text/plain' }, body: text,
});

function fmt(x, d = 6) {
  if (x === null || x === undefined || (typeof x === 'number' && !isFinite(x))) return '—';
  if (typeof x !== 'number') return x;
  return Number(x.toPrecision(d)).toString();
}
function valStr(x) {
  if (x === null || x === undefined || (typeof x === 'number' && !isFinite(x))) return '';
  return String(x);
}
function isMixedType(t) { return typeof t === 'string' && t.includes('+'); }

function waitPlotly() {
  return new Promise((resolve, reject) => {
    let n = 0;
    const t = setInterval(() => {
      if (window.Plotly) { clearInterval(t); resolve(); }
      else if (++n > 120) { clearInterval(t); reject(new Error('Plotly не загрузился')); }
    }, 100);
  });
}

// ---- WebGL renderer -----------------------------------------------------
// Plotly has no global "renderer" switch: 2-D Cartesian traces go to SVG
// unless the trace type ends in "gl" (scattergl, heatmapgl, ...), which draws
// through WebGL on the GPU. Plain scatter traces are converted here, which
// keeps pan/zoom/hover smooth on dense series. `heatmap` stays SVG on purpose:
// `heatmapgl` is deprecated in Plotly 2.x (removal planned) and the diagnostics
// grid is small enough that SVG is not a bottleneck.
let WEBGL_OK = null;
function webglAvailable() {
  if (WEBGL_OK !== null) return WEBGL_OK;
  try {
    const c = document.createElement('canvas');
    WEBGL_OK = !!(window.WebGLRenderingContext &&
      (c.getContext('webgl') || c.getContext('experimental-webgl')));
  } catch (e) { WEBGL_OK = false; }
  return WEBGL_OK;
}
function glTraces(data) {
  if (!Array.isArray(data) || !webglAvailable()) return data;
  return data.map(tr => {
    if (!tr || (tr.type || 'scatter') !== 'scatter') return tr;
    // scattergl works in numeric coordinates only; the coefficient chart puts
    // channel names on a category axis, so such traces stay on SVG.
    if (!numericCoords(tr.x) || !numericCoords(tr.y)) return tr;
    return Object.assign({}, tr, { type: 'scattergl' });
  });
}
function numericCoords(v) {
  if (!Array.isArray(v)) return false;
  for (let i = 0; i < v.length; i++) if (typeof v[i] === 'string') return false;
  return true;
}
// GL canvases default to 1 device pixel per CSS pixel; match the screen so
// WebGL lines and markers stay sharp on HiDPI displays.
function glPixelRatio() {
  return Math.min(window.devicePixelRatio || 1, 2);
}

// Confidence band (low..high around a mean curve) as one filled polygon.
// The WebGL scattergl engine does not implement `fill: 'tonexty'` the way SVG
// does (it fills toward the next trace, not the previous one), so the band is
// built explicitly: upper edge forward, lower edge back, one closed polygon
// per gap-free run. That renders identically in SVG and WebGL.
function bandTrace(x, low, high, fillcolor, name) {
  const num = v => typeof v === 'number' && isFinite(v);
  const px = [];
  const py = [];
  let run = [];
  const flush = () => {
    if (run.length > 1) {
      run.forEach(i => { px.push(x[i]); py.push(high[i]); });
      for (let k = run.length - 1; k >= 0; k--) { px.push(x[run[k]]); py.push(low[run[k]]); }
      px.push(null); py.push(null); // closes the polygon / starts the next one
    }
    run = [];
  };
  for (let i = 0; i < x.length; i++) {
    if (num(x[i]) && num(low[i]) && num(high[i])) run.push(i);
    else flush();
  }
  flush();
  return {
    x: px, y: py, mode: 'lines',
    line: { width: 0, color: 'rgba(0,0,0,0)' },
    fill: 'toself', fillcolor, name, hoverinfo: 'skip',
  };
}

function plot(div, data, layout) {
  if (!div || !window.Plotly) return;
  const base = {
    paper_bgcolor: '#232327', plot_bgcolor: '#232327',
    font: { color: '#ccc', size: 11 },
    margin: { l: 62, r: 18, t: 30, b: 52 },
    legend: { orientation: 'h', y: -0.2 },
    xaxis: { gridcolor: '#333', zerolinecolor: '#333' },
    yaxis: { gridcolor: '#333', zerolinecolor: '#333' },
  };
  Plotly.react(div, glTraces(data), Object.assign(base, layout || {}),
    { responsive: true, displaylogo: false, plotGlPixelRatio: glPixelRatio() });
}

// ========================================================================
// Parameters: reactive model + rendering
// ========================================================================
const TYPES = ['sphere', 'spheroid', 'agglomerate', 'agglomerate-cs',
  'sphere+spheroid', 'sphere+agglomerate'];

const PARAMS = [
  { title: 'Таблицы', fields: [
    { k: 'type', l: 'Набор', t: 'select', o: TYPES, reactive: true },
    { k: 'tables', l: 'Каталог таблиц', t: 'text' },
    { k: 'tableExtrapolate', l: 'Экстраполяция таблиц', t: 'bool' },
    { k: 'tableRefWl', l: 'Опорная λ, µm', t: 'number' },
    { k: 'tableCback4pi', l: 'Cback = 4π', t: 'bool' },
  ]},
  { title: 'Метод', fields: [
    { k: 'method', l: 'Метод', t: 'select', o: ['monotone', 'spline'], reactive: true },
    { k: 'degree', l: 'Степень B-сплайна', t: 'int', when: c => c.args.method === 'spline' },
    { k: 'nBasis', l: 'Базисных функций', t: 'int', when: c => c.args.method === 'spline' },
    { k: 'noZeroBoundary', l: 'Без нулевых границ', t: 'bool', when: c => c.args.method === 'spline' },
    { k: 'vBins', l: 'Бинов (0=авто)', t: 'int', when: c => c.args.method === 'monotone' },
    { k: 'regOrder', l: 'Порядок регуляризации', t: 'int', disabled: c => c.args.method === 'spline' },
    { k: 'kernelOrder', l: 'Порядок ядра', t: 'int' },
    { k: 'solver', l: 'Решатель', t: 'select', o: ['svd', 'chol', 'qr'] },
  ]},
  { title: 'Окна и γ', fields: [
    { k: 'r0Min', l: 'r0 min, µm', t: 'number' },
    { k: 'r0Max', l: 'r0 max, µm', t: 'number' },
    { k: 'nr0', l: 'nr0', t: 'int' },
    { k: 'r1Min', l: 'r1 min, µm', t: 'number' },
    { k: 'r1Max', l: 'r1 max, µm', t: 'number' },
    { k: 'nr1', l: 'nr1', t: 'int' },
    { k: 'minRatio', l: 'min r1/r0', t: 'number' },
    { k: 'best', l: 'best (число/доля)', t: 'number' },
    { k: 'gammaSelect', l: 'Выбор γ', t: 'select', o: ['fixed', 'cv', 'err'], reactive: true },
    { k: 'gammaRel', l: 'γ rel', t: 'number', when: c => c.args.gammaSelect === 'fixed' },
    { k: 'gammaMin', l: 'log10 γ min', t: 'number', when: c => c.args.gammaSelect !== 'fixed' },
    { k: 'gammaMax', l: 'log10 γ max', t: 'number', when: c => c.args.gammaSelect !== 'fixed' },
    { k: 'ngamma', l: 'ngamma', t: 'int', when: c => c.args.gammaSelect !== 'fixed' },
    { k: 'nonneg', l: 'Неотрицательность', t: 'bool', disabled: c => c.args.method === 'monotone' },
    { k: 'absolute', l: 'Абсолютные остатки', t: 'bool' },
  ]},
  { title: 'Ограничения и спектры', fields: [
    { k: 'noSmooth', l: 'Сглаживание среднего', t: 'bool' },
    { k: 'smoothLam', l: 'λ сглаживания', t: 'number' },
    { k: 'rSplit', l: 'r split, µm', t: 'number' },
    { k: 'modes', l: 'Моды', t: 'select', o: ['auto', 'fit', 'stat'] },
    { k: 'depolRatioCons', l: 'Ограничение δ_l', t: 'bool', reactive: true },
    { k: 'depolRatioW', l: 'Вес δ_l', t: 'number', when: c => c.args.depolRatioCons },
    { k: 'depolRatioMode', l: 'Режим δ_l', t: 'select', o: ['func', 'rank'], when: c => c.args.depolRatioCons },
    { k: 'spectra', l: 'Спектры', t: 'bool', reactive: true },
    { k: 'spectrumPoints', l: 'Точек спектра', t: 'int', when: c => c.args.spectra },
    { k: 'spectrumWlMin', l: 'λ min, нм', t: 'number', when: c => c.args.spectra },
    { k: 'spectrumWlMax', l: 'λ max, нм', t: 'number', when: c => c.args.spectra },
  ]},
  { title: 'Смесь sphere + X', when: c => isMixedType(c.args.type), fields: [
    { k: 'sphereFracSet', l: 'Фиксировать долю сфер', t: 'bool', reactive: true },
    { k: 'sphereFrac', l: 'Доля сфер', t: 'number', when: c => c.args.sphereFracSet },
    { k: 'sfracMin', l: 'sfrac min', t: 'number' },
    { k: 'sfracMax', l: 'sfrac max', t: 'number' },
    { k: 'nSfrac', l: 'n sfrac', t: 'int' },
  ]},
  { title: 'Выход', fields: [
    { k: 'outDir', l: 'Каталог результатов', t: 'text' },
    { k: 'plotting', l: 'Графики', t: 'select', o: ['gnuplot', 'internal'] },
    { k: 'plotFormat', l: 'Формат', t: 'select', o: ['pdf', 'png', 'svg'] },
    { k: 'plotBestLimit', l: 'Макс. кривых best', t: 'int' },
  ]},
  { title: 'Дополнительно', fields: [
    { k: 'dxMax', l: 'dx max', t: 'number' },
    { k: 'nrOut', l: 'Точек r на выходе', t: 'int' },
    { k: 'quadOrder', l: 'Порядок квадратуры', t: 'int' },
    { k: 'logSpan', l: 'log span', t: 'number' },
    { k: 'jobs', l: 'Потоки (0=авто)', t: 'int' },
  ]},
  { title: 'Демо', when: c => !c.batchMode && c.demo, fields: [
    { k: 'hasMReal', l: 'Истинное m.real', t: 'bool', reactive: true },
    { k: 'mReal', l: 'm.real', t: 'number', when: c => c.args.hasMReal },
    { k: 'hasMImag', l: 'Истинное m.imag', t: 'bool', reactive: true },
    { k: 'mImag', l: 'm.imag', t: 'number', when: c => c.args.hasMImag },
    { k: 'noise', l: 'Шум', t: 'number' },
    { k: 'seed', l: 'Seed', t: 'int' },
  ]},
];

function initForm() {
  FORM = {
    args: JSON.parse(JSON.stringify((ST && ST.args) || {})),
    demo: !!(ST && ST.demo),
    batchMode: !!(ST && ST.batchMode),
    batchReport: !!(ST && ST.batchReport),
    batchReportOdt: !!(ST && ST.batchReportOdt),
  };
  applyRules();
}

function argFromDom(el) {
  const t = el.dataset.type;
  if (t === 'bool') return el.checked;
  if (t === 'int') return parseInt(el.value || '0', 10);
  if (t === 'number') return el.value === '' ? null : parseFloat(el.value);
  return el.value;
}

function readFormFromDom() {
  document.querySelectorAll('#params [data-arg]').forEach(el => {
    FORM.args[el.dataset.arg] = argFromDom(el);
  });
  document.querySelectorAll('#params [data-arginv]').forEach(el => {
    FORM.args[el.dataset.arginv] = !el.checked;
  });
  document.querySelectorAll('#params [data-flag]').forEach(el => {
    FORM[el.dataset.flag] = el.checked;
  });
}

function applyRules() {
  const a = FORM.args;
  if (a.method === 'monotone') a.nonneg = true;
  if (!isMixedType(a.type)) a.sphereFracSet = false;
  if (a.sphereFracSet &&
      (a.sphereFrac === null || a.sphereFrac === undefined || !isFinite(a.sphereFrac)))
    a.sphereFrac = 0.5;
  if (FORM.batchReport && a.noPlot) a.noPlot = false;
}

function flagObj() {
  return {
    demo: FORM.demo, batchMode: FORM.batchMode,
    batchReport: FORM.batchReport, batchReportOdt: FORM.batchReportOdt,
  };
}

let pushTimer = 0;
function pushState() {
  clearTimeout(pushTimer);
  pushTimer = setTimeout(() => { flushState().catch(e => toast(e.message)); }, 250);
}
async function flushState() {
  ST = await postJ('/api/args', FORM.args);
  ST = await postJ('/api/flags', flagObj());
}

function fieldHtml(f, c) {
  const v = FORM.args[f.k];
  const dis = (f.disabled && f.disabled(c)) ? ' disabled' : '';
  const react = f.reactive ? ' data-reactive' : '';
  if (f.t === 'bool')
    return `<div class="row"><label>${f.l}</label>
      <input type="checkbox" data-arg="${f.k}" data-type="bool"${v ? ' checked' : ''}${dis}${react}></div>`;
  if (f.t === 'select') {
    const opts = f.o.map(o => `<option value="${o}"${String(v) === o ? ' selected' : ''}>${o}</option>`).join('');
    return `<div class="row"><label>${f.l}</label>
      <select data-arg="${f.k}" data-type="string"${dis}${react}>${opts}</select></div>`;
  }
  const type = f.t === 'text' ? 'text' : 'number';
  const step = f.t === 'int' ? '1' : 'any';
  return `<div class="row"><label>${f.l}</label>
    <input type="${type}" step="${step}" data-arg="${f.k}" data-type="${f.t}"
      value="${valStr(v)}"${dis}${react}></div>`;
}

function updateMeasurementHints() {
  if (!ST) return;
  const p = $('#meas-path');
  const c = $('#meas-count');
  if (p) p.textContent = ST.jsonPath || '<редактор>';
  if (c && ST.measurement && ST.measurement.channels)
    c.textContent = String(ST.measurement.channels.length);
}

function measurementsSectionHtml() {
  const ch = (ST && ST.measurement && ST.measurement.channels) ? ST.measurement.channels.length : 0;
  let h = `<section class="block"><h3>Измерения</h3>
    <div class="row"><label>Данные</label><span>
      <label class="radio"><input type="radio" name="demomode" data-flagradio="demo" value="1"${FORM.demo ? ' checked' : ''}>демо</label>
      <label class="radio"><input type="radio" name="demomode" data-flagradio="demo" value="0"${!FORM.demo ? ' checked' : ''}>измерения</label>
    </span></div>`;
  if (!FORM.demo) {
    h += `<div class="row"><label>JSON</label><span class="muted" id="meas-path">${(ST && ST.jsonPath) || '&lt;редактор&gt;'}</span></div>
      <div class="row"><label>Каналов</label><span class="muted" id="meas-count">${ch}</span></div>
      <button id="load-json">Загрузить JSON…</button>`;
  }
  return h + '</section>';
}

function batchCounts() {
  const src = (currentTab === 'batchfile' && BATCH) ? BATCH : ((ST && ST.batch) || {});
  return {
    nAlt: (src.alt && src.alt.length) || 0,
    nch: (src.channels && src.channels.length) || 0,
    ndep: (src.depWl && src.depWl.length) || 0,
  };
}

function updateBatchCounts() {
  const el = $('#batch-counts');
  if (!el) return;
  const c = batchCounts();
  el.textContent = `${c.nAlt} / ${c.nch} / ${c.ndep}`;
}

function updateBatchHints() {
  if (!ST) return;
  const p = $('#batch-path');
  if (p) p.textContent = ST.batchPath || '<редактор>';
  updateBatchCounts();
}

function batchSectionHtml() {
  const a = FORM.args;
  const cnt = batchCounts();
  let h = `<section class="block"><h3>Batch-профиль</h3>
    <div class="row"><label>Файл</label><span class="muted" id="batch-path">${(ST && ST.batchPath) || '&lt;редактор&gt;'}</span></div>
    <button id="load-batch">Загрузить batch…</button>
    <div class="row"><label>Результаты</label><span class="muted">${a.outDir || 'текущий каталог'}</span></div>
    <div class="row"><label>Сглаживание по высоте, м</label>
      <input type="number" step="any" data-arg="batchThin" data-type="number" value="${valStr(a.batchThin)}"></div>
    <div class="row"><label>Ограничение S = α/β по высоте</label>
      <input type="checkbox" data-arg="lidarRatioCons" data-type="bool"${a.lidarRatioCons ? ' checked' : ''} data-reactive></div>`;
  if (a.lidarRatioCons) {
    h += `<div class="row"><label>Вес ограничения S</label>
        <input type="number" step="any" data-arg="lidarRatioW" data-type="number" value="${valStr(a.lidarRatioW)}"></div>
      <div class="row"><label>Итераций S</label>
        <input type="number" step="1" data-arg="lidarRatioIter" data-type="int" value="${valStr(a.lidarRatioIter)}"></div>`;
  }
  h += `<div class="row"><label>Писать графики в файлы</label>
      <input type="checkbox" data-arginv="noPlot"${!a.noPlot ? ' checked' : ''}></div>
    <div class="row"><label>Сохранять отчёт (.docx/.odt)</label>
      <input type="checkbox" data-flag="batchReport"${FORM.batchReport ? ' checked' : ''}></div>`;
  if (FORM.batchReport) {
    h += `<div class="row"><label>Формат отчёта</label>
      <select data-flagsel="batchReportOdt">
        <option value="0"${!FORM.batchReportOdt ? ' selected' : ''}>.docx</option>
        <option value="1"${FORM.batchReportOdt ? ' selected' : ''}>.odt</option>
      </select></div>`;
  }
  h += `<div class="row"><label>Высот / каналов / δ_l</label>
      <span class="muted" id="batch-counts">${cnt.nAlt} / ${cnt.nch} / ${cnt.ndep}</span></div></section>`;
  return h;
}

function renderParams() {
  if (!FORM) initForm();
  const c = { args: FORM.args, demo: FORM.demo, batchMode: FORM.batchMode };
  const host = $('#params');
  const scroll = host.scrollTop;
  let html = `<section class="block"><h3>Режим</h3>
    <div class="row"><label>Режим</label>
      <select data-flagsel="batchMode">
        <option value="0"${!FORM.batchMode ? ' selected' : ''}>Одиночный</option>
        <option value="1"${FORM.batchMode ? ' selected' : ''}>Batch</option>
      </select></div></section>`;
  html += FORM.batchMode ? batchSectionHtml() : measurementsSectionHtml();
  for (const sec of PARAMS) {
    if (sec.when && !sec.when(c)) continue;
    html += `<section class="block"><h3>${sec.title}</h3>`;
    for (const f of sec.fields) {
      if (f.when && !f.when(c)) continue;
      html += fieldHtml(f, c);
    }
    html += '</section>';
  }
  host.innerHTML = html;
  bindParams();
  host.scrollTop = scroll;
}

function bindParams() {
  document.querySelectorAll('#params [data-arg]').forEach(el => {
    el.addEventListener('input', () => { FORM.args[el.dataset.arg] = argFromDom(el); });
    el.addEventListener('change', () => {
      readFormFromDom();
      applyRules();
      pushState();
      if (el.dataset.reactive !== undefined) renderParams();
    });
  });
  document.querySelectorAll('#params [data-arginv]').forEach(el => {
    el.addEventListener('change', () => {
      readFormFromDom();
      applyRules();
      pushState();
    });
  });
  document.querySelectorAll('#params [data-flag]').forEach(el => {
    el.addEventListener('change', () => {
      readFormFromDom();
      applyRules();
      pushState();
      renderParams();
    });
  });
  document.querySelectorAll('#params [data-flagsel]').forEach(el => {
    el.addEventListener('change', () => {
      readFormFromDom();
      FORM[el.dataset.flagsel] = (el.value === '1');
      applyRules();
      pushState();
      renderParams();
    });
  });
  document.querySelectorAll('#params [data-flagradio]').forEach(el => {
    el.addEventListener('change', () => {
      if (!el.checked) return;
      readFormFromDom();
      FORM[el.dataset.flagradio] = (el.value === '1');
      applyRules();
      pushState();
      renderParams();
    });
  });
  const lj = $('#load-json');
  if (lj) lj.onclick = loadMeasurementByPath;
  const lb = $('#load-batch');
  if (lb) lb.onclick = loadBatchByPath;
}

async function loadMeasurementByPath() {
  const p = prompt('Путь к JSON измерений на сервере:', (ST && ST.jsonPath) || 'measurements.json');
  if (!p) return;
  try {
    ST = await postJ('/api/load/measurement', { path: p });
    initForm();
    renderParams();
    if (currentTab === 'json') await renderJson();
    toast('JSON загружен');
  } catch (e) { toast(e.message); }
}
async function loadBatchByPath() {
  const p = prompt('Путь к batch-профилю на сервере:', (ST && ST.batchPath) || 'profile.txt');
  if (!p) return;
  try {
    ST = await postJ('/api/load/batch', { path: p });
    initForm();
    renderParams();
    if (currentTab === 'batchfile') await renderBatchFile();
    toast('Batch загружен');
  } catch (e) { toast(e.message); }
}

// ========================================================================
// Measurement structured editor (lives in the JSON tab)
// ========================================================================
function initMeasurementModel() {
  MEAS = JSON.parse(JSON.stringify((ST && ST.measurement) || { channels: [], depolarization: [] }));
  if (!MEAS.channels) MEAS.channels = [];
  if (!MEAS.depolarization) MEAS.depolarization = [];
}

function renderMeasurement() {
  const host = $('#json-structured');
  if (!host) return;
  if (!MEAS) initMeasurementModel();
  const c = MEAS.channels;
  let html = `<section class="block"><h3>Истинный показатель преломления (справка)</h3>
    <div class="row"><label>m.real</label>
      <input type="checkbox" id="meas-hasre"${MEAS.hasMRe ? ' checked' : ''}>
      <input type="number" step="any" class="narrow" id="meas-mre" value="${valStr(MEAS.mRe)}"></div>
    <div class="row"><label>m.imag</label>
      <input type="checkbox" id="meas-hasim"${MEAS.hasMIm ? ' checked' : ''}>
      <input type="number" step="any" class="narrow" id="meas-mim" value="${valStr(MEAS.mIm)}"></div>
  </section>`;

  html += `<section class="block"><h3>Каналы</h3>
    <table><thead><tr><th>Тип</th><th>λ, нм</th><th>Коэф.</th><th></th></tr></thead><tbody>`;
  c.forEach((ch, i) => {
    html += `<tr>
      <td><select data-mi="${i}" data-mf="kind">
        <option value="beta"${ch.kind === 'beta' ? ' selected' : ''}>β</option>
        <option value="alpha"${ch.kind === 'alpha' ? ' selected' : ''}>α</option></select></td>
      <td><input type="number" step="any" style="width:90px" data-mi="${i}" data-mf="wl" value="${valStr(ch.wlUm * 1e3)}"></td>
      <td><input type="number" step="any" style="width:110px" data-mi="${i}" data-mf="g1" value="${valStr(ch.g1)}"></td>
      <td><button data-mdel="${i}">×</button></td></tr>`;
  });
  html += `</tbody></table>
    <button id="meas-add-beta">+ β</button>
    <button id="meas-add-alpha">+ α</button></section>`;

  const d = MEAS.depolarization;
  html += `<section class="block"><h3>Деполяризация δ_l</h3>
    <table><thead><tr><th>λ, нм</th><th>δ_l, %</th><th></th></tr></thead><tbody>`;
  d.forEach((p, i) => {
    html += `<tr>
      <td><input type="number" step="any" style="width:90px" data-di="${i}" data-df="wl" value="${valStr(p.wlUm * 1e3)}"></td>
      <td><input type="number" step="any" style="width:90px" data-di="${i}" data-df="val" value="${valStr(p.val)}"></td>
      <td><button data-ddel="${i}">×</button></td></tr>`;
  });
  html += `</tbody></table><button id="dep-add">+ δ_l</button></section>`;

  host.innerHTML = html;
  bindMeasurement();
}

function bindMeasurement() {
  const host = $('#json-structured');
  if (!host) return;
  host.querySelectorAll('[data-mi]').forEach(el => {
    el.addEventListener('change', () => {
      const i = +el.dataset.mi, f = el.dataset.mf, ch = MEAS.channels[i];
      if (f === 'kind') ch.kind = el.value;
      else if (f === 'wl') ch.wlUm = parseFloat(el.value) * 1e-3;
      else if (f === 'g1') ch.g1 = parseFloat(el.value);
      scheduleMeasurement();
    });
  });
  host.querySelectorAll('[data-mdel]').forEach(el => {
    el.addEventListener('click', () => {
      MEAS.channels.splice(+el.dataset.mdel, 1);
      renderMeasurement(); scheduleMeasurement(true);
    });
  });
  const ab = $('#meas-add-beta');
  if (ab) ab.onclick = () => { MEAS.channels.push({ kind: 'beta', wlUm: 0.532, g1: 1e-4 }); renderMeasurement(); scheduleMeasurement(true); };
  const aa = $('#meas-add-alpha');
  if (aa) aa.onclick = () => { MEAS.channels.push({ kind: 'alpha', wlUm: 0.532, g1: 3e-4 }); renderMeasurement(); scheduleMeasurement(true); };
  host.querySelectorAll('[data-di]').forEach(el => {
    el.addEventListener('change', () => {
      const i = +el.dataset.di, f = el.dataset.df, p = MEAS.depolarization[i];
      if (f === 'wl') p.wlUm = parseFloat(el.value) * 1e-3;
      else p.val = parseFloat(el.value);
      scheduleMeasurement();
    });
  });
  host.querySelectorAll('[data-ddel]').forEach(el => {
    el.addEventListener('click', () => {
      MEAS.depolarization.splice(+el.dataset.ddel, 1);
      renderMeasurement(); scheduleMeasurement(true);
    });
  });
  const da = $('#dep-add');
  if (da) da.onclick = () => { MEAS.depolarization.push({ wlUm: 0.532, val: 0 }); renderMeasurement(); scheduleMeasurement(true); };
  const hr = $('#meas-hasre'); if (hr) hr.onchange = e => { MEAS.hasMRe = e.target.checked; scheduleMeasurement(); };
  const mr = $('#meas-mre'); if (mr) mr.onchange = e => { MEAS.mRe = parseFloat(e.target.value); scheduleMeasurement(); };
  const hi = $('#meas-hasim'); if (hi) hi.onchange = e => { MEAS.hasMIm = e.target.checked; scheduleMeasurement(); };
  const mi = $('#meas-mim'); if (mi) mi.onchange = e => { MEAS.mIm = parseFloat(e.target.value); scheduleMeasurement(); };
}

let measTimer = 0;
function scheduleMeasurement(immediate) {
  clearTimeout(measTimer);
  const run = async () => {
    try {
      ST = await postJ('/api/measurement', MEAS);
      if (FORM && FORM.demo !== ST.demo) { FORM.demo = ST.demo; renderParams(); }
      else updateMeasurementHints();
    } catch (e) { toast(e.message); }
  };
  if (immediate) run(); else measTimer = setTimeout(run, 300);
}

// ========================================================================
// Tabs
// ========================================================================
const TABS = [
  ['dist', 'Распределение'], ['coef', 'Коэффициенты'], ['moments', 'Моменты'],
  ['depol', 'δ_l'], ['spectra', 'Спектры'], ['ensemble', 'Ансамбль'],
  ['diag', 'Диагностика'], ['batch', 'Batch'], ['json', 'JSON измерений'],
  ['batchfile', 'Batch-файл'],
];

function setupTabs() {
  $('#tabs').innerHTML = TABS.map(([id, name]) => `<button data-tab="${id}">${name}</button>`).join('');
  document.querySelectorAll('#tabs [data-tab]').forEach(b => {
    b.addEventListener('click', () => { currentTab = b.dataset.tab; renderTab(); });
  });
}
function markTab() {
  document.querySelectorAll('#tabs [data-tab]').forEach(b => b.classList.toggle('active', b.dataset.tab === currentTab));
}
function renderTab() {
  markTab();
  switch (currentTab) {
    case 'dist': return renderDist();
    case 'coef': return renderCoef();
    case 'moments': return renderMoments();
    case 'depol': return renderDepol();
    case 'spectra': return renderSpectra();
    case 'ensemble': return renderEnsemble();
    case 'diag': return renderDiag();
    case 'batch': return renderBatch();
    case 'json': return renderJson();
    case 'batchfile': return renderBatchFile();
  }
}

// ========================================================================
// Result tabs
// ========================================================================
async function renderDist() {
  $('#tab-content').innerHTML = `
    <div class="toolbar">
      <label><input type="checkbox" id="t-logy" ${TOG.distLogY ? 'checked' : ''}> лог. шкала Y</label>
      <label><input type="checkbox" id="t-best" ${TOG.showBest ? 'checked' : ''}> показывать решения</label>
      <label>макс. кривых <input type="number" id="t-max" style="width:70px" value="${TOG.maxBest}"></label>
      <button id="exp-json">Экспорт JSON…</button>
      <button id="exp-svg">Экспорт SVG…</button>
      <button id="exp-report">Отчёт .docx/.odt…</button>
    </div>
    <div id="p-dist" class="plot"></div>
    <div id="p-vcum" class="plot sm"></div>`;
  $('#t-logy').onchange = e => { TOG.distLogY = e.target.checked; renderDist(); };
  $('#t-best').onchange = e => { TOG.showBest = e.target.checked; renderDist(); };
  $('#t-max').onchange = e => { TOG.maxBest = +e.target.value; renderDist(); };
  $('#exp-json').onclick = () => exportFile('/api/export/json', 'result.json');
  $('#exp-svg').onclick = () => exportFile('/api/export/plots', 'result.svg');
  $('#exp-report').onclick = () => exportFile('/api/export/report', 'report.docx');
  try {
    const d = await get(`/api/result/distribution?logY=${TOG.distLogY}&showBest=${TOG.showBest}&maxBest=${TOG.maxBest}`);
    if (d.empty || !d.n) { $('#p-dist').innerHTML = '<p class="muted">Нет данных. Выполните расчёт.</p>'; return; }
    const data = [];
    if (d.low && d.high) {
      data.push(bandTrace(d.rGrid, d.low, d.high, 'rgba(90,130,180,0.35)', 'огибающая'));
    }
    (d.best || []).forEach(c => data.push({ x: d.rGrid, y: c, mode: 'lines',
      line: { color: 'rgba(140,140,140,0.35)', width: 1 }, showlegend: false, hoverinfo: 'skip' }));
    data.push({ x: d.rGrid, y: d.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2.2 } });
    if (d.truth) data.push({ x: d.rGrid, y: d.truth, mode: 'lines', name: 'Истинное (демо)', line: { color: '#9a5fb0', width: 2 } });
    plot($('#p-dist'), data, { xaxis: { type: 'log', title: 'r, µm' }, yaxis: { type: TOG.distLogY ? 'log' : 'linear', title: 'dV/dln r, µm³/cm³' } });
    if (d.vcum) plot($('#p-vcum'), [{ x: d.rGrid, y: d.vcum, mode: 'lines', name: 'V(r)', line: { color: '#2e7d32', width: 2 } }], { xaxis: { type: 'log', title: 'r, µm' }, yaxis: { title: 'V(r), µm³/cm³' } });
  } catch (e) { noResult('#tab-content', e); }
}

async function renderCoef() {
  $('#tab-content').innerHTML = `
    <div class="toolbar"><label><input type="checkbox" id="t-clogy" ${TOG.coefLogY ? 'checked' : ''}> лог. шкала Y</label></div>
    <div id="p-coef" class="plot"></div>
    <div id="coef-table"></div>`;
  $('#t-clogy').onchange = e => { TOG.coefLogY = e.target.checked; renderCoef(); };
  try {
    const d = await get(`/api/result/coefficients?logY=${TOG.coefLogY}`);
    plot($('#p-coef'), [
      { x: d.labels, y: d.measured, mode: 'lines+markers', name: 'Измерено', line: { color: '#c0392b' }, marker: { color: '#c0392b' } },
      { x: d.labels, y: d.fit, mode: 'lines+markers', name: 'Восстановлено', line: { color: '#2e7d32' }, marker: { color: '#2e7d32' } },
    ], { xaxis: { title: 'Канал' }, yaxis: { type: TOG.coefLogY ? 'log' : 'linear', title: 'Коэффициент' } });
    let t = '<table><thead><tr><th>Канал</th><th>Измерено</th><th>Восстановлено</th><th>Отн. ошибка, %</th></tr></thead><tbody>';
    d.rows.forEach(r => { t += `<tr><td>${r.label}</td><td>${fmt(r.measured)}</td><td>${fmt(r.fit)}</td><td>${fmt(r.relErr)}</td></tr>`; });
    t += '</tbody></table>';
    $('#coef-table').innerHTML = t;
  } catch (e) { noResult('#tab-content', e); }
}

async function renderMoments() {
  $('#tab-content').innerHTML = '<p class="muted">Загрузка…</p>';
  try {
    const d = await get('/api/result/moments');
    const m = d.moments;
    const row = (a, b) => `<tr><td>${a}</td><td>${b}</td></tr>`;
    let h = '<h2>Моменты</h2><table><tbody>';
    h += row('Концентрация N, см⁻³', fmt(m.N));
    h += row('Средний объём, µm³', fmt(m.volMean));
    h += row('Объёмная концентрация, µm³/см³', fmt(m.volConc));
    h += row('Эффективный радиус, µm', fmt(m.reff));
    h += row('Покрытие, µm', `${fmt(m.rcovMin)} … ${fmt(m.rcovMax)}`);
    h += row('Доля покрытия', fmt(m.covFrac));
    h += row('Средний m', `${fmt(m.mRe)} ${m.mIm >= 0 ? '+' : ''}${fmt(m.mIm)}j`);
    h += '</tbody></table>';
    h += '<h2>Логнормальные моды</h2><table><thead><tr><th>Мода</th><th>V, µm³/см³</th><th>r, µm</th><th>σ</th><th>Метод</th></tr></thead><tbody>';
    ['fine', 'coarse', 'overall'].forEach(k => {
      const s = d.modes[k] || {};
      h += `<tr><td>${k}</td><td>${fmt(s.V)}</td><td>${fmt(s.rm)}</td><td>${fmt(s.sigma)}</td><td>${s.ok ? s.method : '—'}</td></tr>`;
    });
    h += '</tbody></table>';
    if (d.sfracMix) h += `<p>Доля сфер: ${fmt(d.sfracNum)} (${fmt(d.sfracNumLow)} … ${fmt(d.sfracNumHigh)})</p>`;
    $('#tab-content').innerHTML = h;
  } catch (e) { noResult('#tab-content', e); }
}

async function renderDepol() {
  $('#tab-content').innerHTML = '<div id="p-depol" class="plot"></div>';
  try {
    const d = await get('/api/result/depol');
    plot($('#p-depol'), [
      { x: d.calcWl, y: d.calc, mode: 'lines+markers', name: 'Расчёт', line: { color: '#2e7d32' }, marker: { color: '#2e7d32' } },
      { x: d.measWl, y: d.meas, mode: 'markers', name: 'Измерено', marker: { color: '#c0392b', size: 7 } },
    ], { xaxis: { title: 'λ, нм' }, yaxis: { title: 'δ<sub>l</sub>, %' } });
  } catch (e) { noResult('#tab-content', e); }
}

async function renderSpectra() {
  $('#tab-content').innerHTML = '<p class="muted">Загрузка…</p>';
  try {
    const d = await get('/api/result/spectra');
    if (!d.available) { $('#tab-content').innerHTML = '<p class="muted">Спектры не рассчитывались.</p>'; return; }
    let h = '';
    d.panels.forEach((p, i) => {
      const head = p.suffix === 'depol'
        ? '<h2>Linear depolarization δ<sub>l</sub>(λ)</h2>'
        : `<h2>${p.title}</h2>`;
      h += `${head}<div id="sp-${i}" class="plot sm"></div>`;
    });
    $('#tab-content').innerHTML = h || '<p class="muted">Нет панелей спектров.</p>';
    d.panels.forEach((p, i) => {
      const data = [];
      if (p.low && p.high) {
        data.push(bandTrace(p.wlNm, p.low, p.high, 'rgba(90,130,180,0.30)', 'огибающая'));
      }
      data.push({ x: p.wlNm, y: p.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2 } });
      if (p.meas.length) data.push({ x: p.meas.map(q => q.x), y: p.meas.map(q => q.y), mode: 'markers', name: 'Измерено', marker: { color: '#c0392b', size: 7 } });
      if (p.computed.length) data.push({ x: p.computed.map(q => q.x), y: p.computed.map(q => q.y), mode: 'markers', name: 'Расчёт по распределению', marker: { color: '#2b4a63', size: 7, symbol: 'square' } });
      // Bundled plotly has no MathJax engine, so LaTeX ($...$) stays literal.
      // Plotly renders <i>/<sub>/<sup> markup natively in SVG text.
      const isDepol = p.suffix === 'depol';
      const layout = {
        xaxis: { title: 'λ, нм' },
        yaxis: { title: isDepol ? 'δ<sub>l</sub>, %' : p.ylabel, type: p.sciY ? 'log' : 'linear' },
      };
      plot($('#sp-' + i), data, layout);
    });
  } catch (e) { noResult('#tab-content', e); }
}

async function renderEnsemble() {
  $('#tab-content').innerHTML = '<p class="muted">Загрузка…</p>';
  try {
    const d = await get('/api/result/ensemble');
    if (!d.n) { $('#tab-content').innerHTML = '<p class="muted">Нет решений.</p>'; return; }
    const shown = (d.shown !== undefined && d.shown !== null) ? d.shown : d.n;
    if (TOG.ensSel >= shown) TOG.ensSel = 0;
    let h = `<p>Решений (best): ${shown} из ${d.n}; окон: ${d.nW}; m: ${d.nM}</p>`;
    h += '<table><thead><tr><th>#</th><th>m</th><th>r0</th><th>r1</th><th>deg/bins</th><th>γ</th><th>err</th><th>sfrac</th></tr></thead><tbody>';
    d.rows.forEach(r => {
      const cls = r.i === TOG.ensSel ? ' class="sel"' : '';
      h += `<tr data-ens="${r.i}"${cls}><td>${r.i + 1}</td><td>${fmt(r.mRe)}${r.mIm >= 0 ? '+' : ''}${fmt(r.mIm)}j</td>
        <td>${fmt(r.r0)}</td><td>${fmt(r.r1)}</td><td>${r.degree} / ${r.bins}</td>
        <td>${fmt(r.gamma)}</td><td>${fmt(r.err)}</td><td>${fmt(r.sfrac)}</td></tr>`;
    });
    h += '</tbody></table><div id="p-ens" class="plot"></div>';
    $('#tab-content').innerHTML = h;
    document.querySelectorAll('[data-ens]').forEach(tr => {
      tr.onclick = () => { TOG.ensSel = +tr.dataset.ens; renderEnsemble(); };
    });
    const c = await get('/api/result/ensemble/curve?i=' + TOG.ensSel);
    if (c.error) { $('#p-ens').innerHTML = `<p class="error">${c.error}</p>`; return; }
    plot($('#p-ens'), [
      { x: c.rGrid, y: c.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2 } },
      { x: c.rGrid, y: c.curve, mode: 'lines', name: 'Решение', line: { color: '#c0392b', width: 1.8 } },
    ], { xaxis: { type: 'log', title: 'r, µm' }, yaxis: { title: 'dV/dln r, µm³/cm³' } });
  } catch (e) { noResult('#tab-content', e); }
}

async function renderDiag() {
  $('#tab-content').innerHTML = `
    <div class="toolbar">
      <label>Модель m <select id="d-model"></select></label>
      <label><input type="checkbox" id="d-cond" ${TOG.diagCond ? 'checked' : ''}> cond (иначе ||A||)</label>
    </div>
    <div id="p-diag" class="plot" style="height:460px"></div>`;
  try {
    const models = await get('/api/result/diagnostics/models');
    const sel = $('#d-model');
    sel.innerHTML = models.map(m => `<option value="${m.index}">${fmt(m.mRe)} ${m.mIm >= 0 ? '+' : ''}${fmt(m.mIm)}j</option>`).join('');
    if (TOG.diagM >= models.length) TOG.diagM = 0;
    sel.value = String(TOG.diagM);
    sel.onchange = e => { TOG.diagM = +e.target.value; renderDiag(); };
    $('#d-cond').onchange = e => { TOG.diagCond = e.target.checked; renderDiag(); };
    const d = await get(`/api/result/diagnostics?m=${TOG.diagM}&cond=${TOG.diagCond}`);
    if (d.empty) { $('#p-diag').innerHTML = '<p class="muted">Нет данных диагностики.</p>'; return; }
    const n0 = d.r0.length, n1 = d.r1.length;
    const z = [];
    for (let i = 0; i < n1; ++i) { const row = []; for (let j = 0; j < n0; ++j) row.push(d.z[i * n0 + j]); z.push(row); }
    plot($('#p-diag'), [{ x: d.r0, y: d.r1, z, type: 'heatmap', colorscale: 'Viridis', zmin: d.lo, zmax: d.hi, colorbar: { title: TOG.diagCond ? 'log10 cond' : '||A||' } }],
      { xaxis: { type: 'log', title: 'r0, µm' }, yaxis: { type: 'log', title: 'r1, µm' } });
  } catch (e) { noResult('#tab-content', e); }
}

async function renderBatch() {
  $('#tab-content').innerHTML = `
    <div class="toolbar">
      <label><input type="checkbox" id="b-logy" ${TOG.batchLogY ? 'checked' : ''}> лог. Y распределения</label>
      <label><input type="checkbox" id="b-clogy" ${TOG.batchCoefLogY ? 'checked' : ''}> лог. Y коэффициентов</label>
      <label><input type="checkbox" id="b-best" ${TOG.batchShowBest ? 'checked' : ''}> решения</label>
      <button id="b-exp-report">Отчёт batch .docx/.odt…</button>
    </div>
    <div id="b-table"></div>
    <div id="b-altitude"></div>
    <div id="b-summary"></div>`;
  $('#b-logy').onchange = e => { TOG.batchLogY = e.target.checked; renderBatch(); };
  $('#b-clogy').onchange = e => { TOG.batchCoefLogY = e.target.checked; renderBatch(); };
  $('#b-best').onchange = e => { TOG.batchShowBest = e.target.checked; renderBatch(); };
  $('#b-exp-report').onclick = () => exportFile('/api/export/batch-report', 'batch_report.docx');
  try {
    const t = await get('/api/batch/table');
    if (!t.nAlt) { $('#b-table').innerHTML = '<p class="muted">Нет результата batch.</p>'; return; }
    let h = '<table><thead><tr><th>H, м</th><th>Err, %</th><th>V</th><th>Vc</th><th>Vf</th><th>N, см⁻³</th><th>reff</th><th>m</th>' + (t.withSfrac ? '<th>sfrac</th>' : '') + '</tr></thead><tbody>';
    t.rows.forEach((r, i) => {
      const cls = i === TOG.batchSel ? ' class="sel"' : '';
      h += `<tr data-brow="${i}"${cls}><td>${fmt(r.alt)}</td><td>${fmt(r.errPct)}</td><td>${fmt(r.V)}</td>
        <td>${fmt(r.Vc)}</td><td>${fmt(r.Vf)}</td><td>${fmt(r.Nc)}</td><td>${fmt(r.reff)}</td>
        <td>${fmt(r.mRe)}${r.mIm >= 0 ? '+' : ''}${fmt(r.mIm)}j</td>` + (t.withSfrac ? `<td>${fmt(r.sfrac)}</td>` : '') + '</tr>';
    });
    h += '</tbody></table>';
    $('#b-table').innerHTML = h;
    document.querySelectorAll('[data-brow]').forEach(tr => {
      tr.onclick = () => { TOG.batchSel = +tr.dataset.brow; renderBatch(); };
    });
    if (TOG.batchSel >= t.nAlt) TOG.batchSel = 0;

    const a = await get(`/api/batch/altitude?i=${TOG.batchSel}&logY=${TOG.batchLogY}&coefLogY=${TOG.batchCoefLogY}&showBest=${TOG.batchShowBest}&maxBest=${TOG.maxBest}`);
    $('#b-altitude').innerHTML = `<h2>Высота ${fmt(a.alt)} м</h2>
      <div id="ba-dist" class="plot"></div><div id="ba-coef" class="plot"></div><div id="ba-spectra"></div>`;
    if (a.distribution && !a.distribution.empty) {
      plotDistribution($('#ba-dist'), a.distribution, TOG.batchLogY);
      plotCoefficients($('#ba-coef'), a.coefficients, TOG.batchCoefLogY);
    }
    if (a.spectra && a.spectra.available) plotSpectraInto('#ba-spectra', a.spectra);

    const s = await get('/api/batch/summary');
    $('#b-summary').innerHTML = '<h2>Сводные профили</h2><div id="bs-err" class="plot sm"></div><div id="bs-vol" class="plot sm"></div><div id="bs-rad" class="plot sm"></div><div id="bs-n" class="plot sm"></div><div id="bs-sigma" class="plot sm"></div><div id="bs-S" class="plot sm"></div><div id="bs-dpol" class="plot sm"></div><div id="bs-sfrac" class="plot sm"></div><h2>Показатель преломления по высоте</h2><div id="bs-refr" class="plot sm"></div>';
    const vs = (id, title, xlabel, series, logX) => {
      const el = $(id);
      if (!el) return;
      const head = document.createElement('h2');
      head.innerHTML = title;
      el.parentNode.insertBefore(head, el);
      const data = series.map(x => ({ x: x.values, y: s.alt, mode: 'lines+markers', name: x.name }));
      plot(el, data, { xaxis: { title: xlabel, type: logX ? 'log' : 'linear' }, yaxis: { title: 'H, м' } });
    };
    vs('#bs-err', 'Средняя относительная ошибка, %', 'Err, %', [{ name: 'Err', values: s.errPct }], true);
    vs('#bs-vol', 'Объёмная концентрация мод', 'V, µm³/см³', [{ name: 'V', values: s.V }, { name: 'Vc', values: s.Vc }, { name: 'Vf', values: s.Vf }], true);
    vs('#bs-rad', 'Радиусы мод', 'r, µm', [{ name: 'rmf', values: s.rmf }, { name: 'rmc', values: s.rmc }, { name: 'reff', values: s.reff }], true);
    vs('#bs-n', 'Счётная концентрация', 'N, см⁻³', [{ name: 'N', values: s.Nc }], true);
    vs('#bs-sigma', 'Ширины логнормальных мод', 'σ', [{ name: 'σf', values: s.sigmaF }, { name: 'σc', values: s.sigmaC }, { name: 'σ', values: s.sigmaO }], false);
    if (s.S && s.S.length) vs('#bs-S', 'Лидарное отношение S = α/β', 'S, ср', s.S, true);
    if (s.dpol && s.dpol.length) vs('#bs-dpol', 'Линейная деполяризация δ<sub>l</sub>', 'δ<sub>l</sub>, %', s.dpol, false);
    if (s.sfrac) vs('#bs-sfrac', 'Доля сфер по объёму', 'sfrac', [{ name: 'sfrac', values: s.sfrac.mean }, { name: 'низ', values: s.sfrac.low }, { name: 'верх', values: s.sfrac.high }], false);
    // Refractive index vs height: real part on the bottom X axis, |imag| on
    // the top X axis, sharing the height Y axis.
    if (t.rows && t.rows.length) {
      plot($('#bs-refr'), [
        { x: t.rows.map(r => r.mRe), y: t.rows.map(r => r.alt), xaxis: 'x', yaxis: 'y', mode: 'lines+markers', name: 'Действительная часть' },
        { x: t.rows.map(r => Math.abs(r.mIm)), y: t.rows.map(r => r.alt), xaxis: 'x2', yaxis: 'y', mode: 'lines+markers', name: 'Мнимая часть' },
      ], {
        margin: { l: 64, r: 22, t: 64, b: 64 },
        xaxis: { title: 'Действительная часть' },
        xaxis2: { title: 'Мнимая часть', overlaying: 'x', side: 'top', anchor: 'y' },
        yaxis: { title: 'H, м' },
      });
    }
  } catch (e) { noResult('#tab-content', e); }
}

function plotDistribution(div, d, logY) {
  if (!d || d.empty || !d.n) { div.innerHTML = '<p class="muted">Нет данных распределения.</p>'; return; }
  const data = [];
  if (d.low && d.high) {
    data.push(bandTrace(d.rGrid, d.low, d.high, 'rgba(90,130,180,0.35)', 'огибающая'));
  }
  (d.best || []).forEach(c => data.push({ x: d.rGrid, y: c, mode: 'lines', line: { color: 'rgba(140,140,140,0.35)', width: 1 }, showlegend: false, hoverinfo: 'skip' }));
  data.push({ x: d.rGrid, y: d.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2.2 } });
  plot(div, data, { xaxis: { type: 'log', title: 'r, µm' }, yaxis: { type: logY ? 'log' : 'linear', title: 'dV/dln r, µm³/cm³' } });
}

function plotCoefficients(div, d, logY) {
  plot(div, [
    { x: d.labels, y: d.measured, mode: 'lines+markers', name: 'Измерено', line: { color: '#c0392b' }, marker: { color: '#c0392b' } },
    { x: d.labels, y: d.fit, mode: 'lines+markers', name: 'Восстановлено', line: { color: '#2e7d32' }, marker: { color: '#2e7d32' } },
  ], { xaxis: { title: 'Канал' }, yaxis: { type: logY ? 'log' : 'linear', title: 'Коэффициент' } });
}

function plotSpectraInto(sel, sp) {
  if (!sp.available) { $(sel).innerHTML = '<p class="muted">Спектры не рассчитывались.</p>'; return; }
  let h = '';
  sp.panels.forEach((p, i) => {
    const head = p.suffix === 'depol'
      ? '<h2>Linear depolarization δ<sub>l</sub>(λ)</h2>'
      : `<h2>${p.title}</h2>`;
    h += `${head}<div id="bsp-${i}" class="plot sm"></div>`;
  });
  $(sel).innerHTML = h;
  sp.panels.forEach((p, i) => {
    const data = [];
    if (p.low && p.high) {
      data.push(bandTrace(p.wlNm, p.low, p.high, 'rgba(90,130,180,0.30)', 'огибающая'));
    }
    data.push({ x: p.wlNm, y: p.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2 } });
    if (p.meas.length) data.push({ x: p.meas.map(q => q.x), y: p.meas.map(q => q.y), mode: 'markers', name: 'Измерено', marker: { color: '#c0392b', size: 7 } });
    if (p.computed.length) data.push({ x: p.computed.map(q => q.x), y: p.computed.map(q => q.y), mode: 'markers', name: 'Расчёт', marker: { color: '#2b4a63', size: 7, symbol: 'square' } });
    const isDepol = p.suffix === 'depol';
    const layout = {
      xaxis: { title: 'λ, нм' },
      yaxis: { title: isDepol ? 'δ<sub>l</sub>, %' : p.ylabel, type: p.sciY ? 'log' : 'linear' },
    };
    plot($('#bsp-' + i), data, layout);
  });
}

// ========================================================================
// JSON measurements tab (structured editor + raw text)
// ========================================================================
async function renderJson() {
  $('#tab-content').innerHTML = `
    <div class="toolbar">
      <button id="j-refresh">Обновить</button>
      <button id="j-load">Загрузить файл…</button>
      <button id="j-save">Сохранить в файл…</button>
      <label><input type="checkbox" id="j-raw"${JSON_RAW ? ' checked' : ''}> Текстовый режим</label>
    </div>
    <div id="j-body"></div>`;
  $('#j-raw').onchange = async e => {
    const wasRaw = JSON_RAW;
    JSON_RAW = e.target.checked;
    if (wasRaw && !JSON_RAW) {
      const ta = $('#j-text');
      if (ta) {
        try {
          ST = await postT('/api/measurement/parse', ta.value);
          if (FORM && FORM.demo !== ST.demo) FORM.demo = ST.demo;
          renderParams();
        } catch (err) { toast(err.message); }
      }
    }
    renderJsonBody();
  };
  $('#j-refresh').onclick = () => renderJsonBody();
  $('#j-load').onclick = loadMeasurementByPath;
  $('#j-save').onclick = saveMeasurementByPath;
  renderJsonBody();
}

async function renderJsonBody() {
  const body = $('#j-body');
  if (!body) return;
  if (JSON_RAW) {
    body.innerHTML = `<div class="toolbar"><button id="j-apply">Применить текст</button></div>
      <textarea id="j-text"></textarea>`;
    try { const d = await get('/api/measurement/json'); $('#j-text').value = d.text; } catch (e) { /* ignore */ }
    $('#j-apply').onclick = async () => {
      try {
        ST = await postT('/api/measurement/parse', $('#j-text').value);
        if (FORM && FORM.demo !== ST.demo) FORM.demo = ST.demo;
        renderParams();
        renderJsonBody();
        toast('JSON применён');
      } catch (e) { toast(e.message); }
    };
  } else {
    body.innerHTML = '<div id="json-structured"></div>';
    initMeasurementModel();
    renderMeasurement();
  }
}

async function saveMeasurementByPath() {
  const p = prompt('Сохранить JSON в файл:', (ST && ST.jsonPath) || 'measurements.json');
  if (!p) return;
  try {
    if (JSON_RAW && $('#j-text')) {
      ST = await postT('/api/measurement/parse', $('#j-text').value);
      initMeasurementModel();
    }
    ST = await postJ('/api/save/measurement', { path: p });
    if (currentTab === 'json') renderJsonBody();
    updateMeasurementHints();
    toast('JSON сохранён');
  } catch (e) { toast(e.message); }
}

// ========================================================================
// Batch-file tab (structured editor + raw text)
// ========================================================================
async function renderBatchFile() {
  $('#tab-content').innerHTML = `
    <div class="toolbar">
      <button id="bf-refresh">Обновить</button>
      <button id="bf-load">Загрузить файл…</button>
      <button id="bf-save">Сохранить в файл…</button>
      <label><input type="checkbox" id="bf-raw"${BATCH_RAW ? ' checked' : ''}> Текстовый режим</label>
    </div>
    <div id="bf-body"></div>`;
  $('#bf-raw').onchange = async e => {
    const wasRaw = BATCH_RAW;
    BATCH_RAW = e.target.checked;
    if (wasRaw && !BATCH_RAW) {
      const ta = $('#bf-text');
      if (ta) {
        try { ST = await postT('/api/batch/parse', ta.value); }
        catch (err) { toast(err.message); }
      }
    }
    renderBatchFileBody();
  };
  $('#bf-refresh').onclick = () => renderBatchFileBody();
  $('#bf-load').onclick = loadBatchByPath;
  $('#bf-save').onclick = saveBatchByPath;
  renderBatchFileBody();
}

async function renderBatchFileBody() {
  const body = $('#bf-body');
  if (!body) return;
  if (BATCH_RAW) {
    body.innerHTML = `<div class="toolbar"><button id="bf-apply">Применить текст</button></div>
      <textarea id="bf-text"></textarea>`;
    try { const d = await get('/api/batch/text'); $('#bf-text').value = d.text || ''; } catch (e) { /* ignore */ }
    $('#bf-apply').onclick = async () => {
      try { ST = await postT('/api/batch/parse', $('#bf-text').value); await renderBatchFile(); toast('Batch-текст применён'); }
      catch (e) { toast(e.message); }
    };
  } else {
    body.innerHTML = '<div id="bf-table"></div>';
    initBatchModel();
    renderBatchTable();
  }
}

function initBatchModel() {
  BATCH = JSON.parse(JSON.stringify((ST && ST.batch) || { channels: [], alt: [], data: [], depWl: [], dep: [] }));
  if (!BATCH.channels) BATCH.channels = [];
  if (!BATCH.alt) BATCH.alt = [];
  if (!BATCH.data) BATCH.data = [];
  if (!BATCH.depWl) BATCH.depWl = [];
  if (!BATCH.dep) BATCH.dep = [];
}

function renderBatchTable() {
  const host = $('#bf-table');
  if (!host) return;
  if (!BATCH) initBatchModel();
  const nch = BATCH.channels.length, ndep = BATCH.depWl.length;
  let h = '<table><thead><tr><th>H, м</th>';
  BATCH.channels.forEach(c => h += `<th>${c.name || (c.kind === 'beta' ? 'β' : 'α') + ' ' + fmt(c.wlUm * 1e3)}</th>`);
  BATCH.depWl.forEach(w => h += `<th>dep ${fmt(w * 1e3)}</th>`);
  h += '</tr></thead><tbody>';
  if (!BATCH.alt.length) h += `<tr><td colspan="${1 + nch + ndep}" class="muted">Профиль не загружен</td></tr>`;
  BATCH.alt.forEach((a, i) => {
    h += `<tr><td><input type="number" step="any" style="width:90px" data-balt="${i}" value="${valStr(a)}"></td>`;
    for (let j = 0; j < nch; ++j) h += `<td><input type="number" step="any" style="width:100px" data-bd="${i}_${j}" value="${valStr(BATCH.data[i * nch + j])}"></td>`;
    for (let j = 0; j < ndep; ++j) h += `<td><input type="number" step="any" style="width:90px" data-bp="${i}_${j}" value="${valStr(BATCH.dep[i * ndep + j])}"></td>`;
    h += '</tr>';
  });
  h += '</tbody></table><button id="bf-addalt">+ высота</button> <button id="bf-delalt">- высота</button>';
  host.innerHTML = h;

  host.querySelectorAll('[data-balt]').forEach(el => {
    el.onchange = () => { BATCH.alt[+el.dataset.balt] = parseFloat(el.value); postBatch(); };
  });
  host.querySelectorAll('[data-bd]').forEach(el => {
    el.onchange = () => { const [i, j] = el.dataset.bd.split('_').map(Number); BATCH.data[i * nch + j] = parseFloat(el.value); postBatch(); };
  });
  host.querySelectorAll('[data-bp]').forEach(el => {
    el.onchange = () => { const [i, j] = el.dataset.bp.split('_').map(Number); BATCH.dep[i * ndep + j] = parseFloat(el.value); postBatch(); };
  });
  const add = $('#bf-addalt');
  if (add) add.onclick = () => {
    BATCH.alt.push(0);
    for (let j = 0; j < nch; ++j) BATCH.data.push(0);
    for (let j = 0; j < ndep; ++j) BATCH.dep.push(0);
    renderBatchTable(); postBatch();
  };
  const del = $('#bf-delalt');
  if (del) del.onclick = () => {
    if (!BATCH.alt.length) return;
    BATCH.alt.pop();
    for (let j = 0; j < nch; ++j) BATCH.data.pop();
    for (let j = 0; j < ndep; ++j) BATCH.dep.pop();
    renderBatchTable(); postBatch();
  };
  updateBatchHints();
}

let batchTimer = 0;
function postBatch() {
  clearTimeout(batchTimer);
  batchTimer = setTimeout(async () => {
    try { ST = await postJ('/api/batch', BATCH); }
    catch (e) { toast(e.message); }
  }, 300);
}

async function saveBatchByPath() {
  const p = prompt('Сохранить batch-профиль в файл:', (ST && ST.batchPath) || 'profile.txt');
  if (!p) return;
  try {
    if (BATCH_RAW && $('#bf-text')) {
      ST = await postT('/api/batch/parse', $('#bf-text').value);
    }
    ST = await postJ('/api/save/batch', { path: p });
    if (currentTab === 'batchfile') await renderBatchFile();
    updateBatchHints();
    toast('Batch сохранён');
  } catch (e) { toast(e.message); }
}

// ========================================================================
// Exports
// ========================================================================
async function exportFile(endpoint, defName) {
  const p = prompt('Путь для сохранения на сервере:', ((ST && ST.args && ST.args.outDir) ? ST.args.outDir + '/' : '') + defName);
  if (!p) return;
  try { const r = await postJ(endpoint, { path: p }); toast('Сохранено: ' + (r.path || p)); }
  catch (e) { toast(e.message); }
}

// ========================================================================
// Status / log / misc
// ========================================================================
function updateStatus(s) {
  $('#status').textContent = s.status || '';
  $('#memory').textContent = s.memory ? ('Память: ' + (s.memory / 1048576).toFixed(1) + ' МБ') : '';
  const pct = (s.fraction >= 0) ? Math.round(s.fraction * 100) : null;
  $('#progress-bar').style.width = pct === null ? '100%' : pct + '%';
  $('#progress-bar').style.opacity = pct === null ? '0.25' : '1';
  $('#progress-text').textContent = s.running
    ? `${s.stage || ''}${pct !== null ? ' — ' + pct + '%' : ''} ${s.message || ''}`
    : (s.status || 'Готово');
  $('#btn-run').disabled = s.running;
  $('#btn-batch').disabled = s.running;
  $('#btn-cancel').disabled = !s.running;
  // A finished run opens its results: single -> distribution, batch -> the
  // batch tab. The trigger is the status text, not `running`: the worker
  // clears `running` before the session has drained the result, so switching
  // on it would show an empty tab. Editors are left alone.
  const finished = (lastStatusText !== null && s.status !== lastStatusText)
    ? s.status : '';
  lastStatusText = s.status;
  const target = finished === 'Расчёт завершён' ? 'dist'
    : (finished === 'Batch завершён' ? 'batch' : '');
  if (target && !EDITOR_TABS.includes(currentTab)) {
    currentTab = target;
    renderTab();
  } else if (wasRunning && !s.running && RESULT_TABS.includes(currentTab)) {
    renderTab();
  }
  wasRunning = s.running;
}

function appendLog(lines) {
  const box = $('#log');
  const auto = $('#log-autoscroll') ? $('#log-autoscroll').checked : true;
  for (const ln of lines) {
    const d = document.createElement('div');
    if (ln.warning) d.className = 'log-warn';
    d.textContent = ln.text;
    box.appendChild(d);
  }
  while (box.childElementCount > 5000) box.removeChild(box.firstChild);
  if (auto) box.scrollTop = box.scrollHeight;
}

async function pollStatus() { try { updateStatus(await get('/api/status')); } catch (e) { /* ignore */ } }
async function pollLog() {
  try { const l = await get('/api/log?since=' + logSeq); logSeq = l.seq; if (l.lines.length) appendLog(l.lines); }
  catch (e) { /* ignore */ }
}

let toastTimer = 0;
function toast(msg) {
  let t = $('#toast');
  if (!t) {
    t = document.createElement('div');
    t.id = 'toast';
    t.style.cssText = 'position:fixed;right:16px;bottom:16px;max-width:420px;background:#3a2a2a;color:#fdd;border:1px solid #a55;border-radius:6px;padding:8px 12px;font-size:12px;z-index:99;white-space:pre-wrap';
    document.body.appendChild(t);
  }
  t.textContent = msg;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { t.remove(); }, 6000);
}

function noResult(sel, e) {
  $(sel).innerHTML = `<p class="muted">${e && e.message ? e.message : 'Нет данных'}</p>`;
}

// ========================================================================
// Init
// ========================================================================
async function loadState() { ST = await get('/api/state'); }

async function init() {
  try { await waitPlotly(); } catch (e) { toast(e.message); }
  setupTabs();
  try {
    await loadState();
    initForm();
    renderParams();
    renderTab();
  } catch (e) {
    toast('Не удалось получить состояние: ' + e.message);
  }
  $('#btn-run').onclick = async () => {
    try {
      FORM.batchMode = false; await flushState(); await postJ('/api/run?mode=single', {}); pollStatus();
      if (RESULT_TABS.includes(currentTab)) renderTab();
    } catch (e) { toast(e.message); }
  };
  $('#btn-batch').onclick = async () => {
    try {
      FORM.batchMode = true; renderParams(); await flushState(); await postJ('/api/run?mode=batch', {}); pollStatus();
      if (RESULT_TABS.includes(currentTab)) renderTab();
    } catch (e) { toast(e.message); }
  };
  $('#btn-cancel').onclick = async () => {
    try { await postJ('/api/cancel', {}); } catch (e) { toast(e.message); }
  };
  $('#btn-about').onclick = async () => {
    try { const a = await get('/api/about'); alert(`${a.title}\n\n${a.author}\n${a.institute}\n\n${a.note}`); }
    catch (e) { toast(e.message); }
  };
  const logClear = $('#log-clear');
  if (logClear) logClear.onclick = async () => {
    try { await postJ('/api/log/clear', {}); $('#log').innerHTML = ''; }
    catch (e) { toast(e.message); }
  };
  pollStatus(); pollLog();
  setInterval(pollStatus, 500);
  setInterval(pollLog, 600);
}

document.addEventListener('DOMContentLoaded', init);
