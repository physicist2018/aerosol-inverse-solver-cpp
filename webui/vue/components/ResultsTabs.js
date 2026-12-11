// SPDX-License-Identifier: GPL-3.0-or-later
// Results tabs. Mirrors gui/plot_views.cpp. Distribution, Coefficients,
// Moments, Depolarization, Spectra, Ensemble, Diagnostics and Batch.
// JSON / Batch-file editors come in a later stage.

import { defineComponent, ref, computed, watch, onMounted } from '../vue.esm-browser.prod.js';
import { store } from '../store.js';
import * as api from '../api.js';
import { showAlert, askText } from '../dialog.js';
import PlotlyChart from './PlotlyChart.js';
import JsonTab from './JsonTab.js';
import BatchFileTab from './BatchFileTab.js';

const TABS = [
  ['dist', 'Распределение'], ['coef', 'Коэффициенты'], ['moments', 'Моменты'],
  ['depol', 'δ_l'], ['spectra', 'Спектры'], ['ensemble', 'Ансамбль'],
  ['diag', 'Диагностика'], ['batch', 'Batch'], ['json', 'JSON измерений'],
  ['batchfile', 'Batch-файл'],
];

function fmt(x, d = 6) {
  if (x === null || x === undefined || (typeof x === 'number' && !isFinite(x))) return '—';
  if (typeof x !== 'number') return x;
  return Number(x.toPrecision(d)).toString();
}
function mfmt(re, im) { return `${fmt(re)}${im >= 0 ? '+' : ''}${fmt(im)}j`; }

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

// Build Plotly band + mean traces for a distribution-like object.
function distTraces(d, logY) {
  if (!d || d.empty || !d.n) return [];
  const out = [];
  if (d.low && d.high) {
    out.push(bandTrace(d.rGrid, d.low, d.high, 'rgba(90,130,180,0.35)', 'огибающая'));
  }
  (d.best || []).forEach(c => out.push({
    x: d.rGrid, y: c, mode: 'lines',
    line: { color: 'rgba(140,140,140,0.35)', width: 1 }, showlegend: false, hoverinfo: 'skip',
  }));
  out.push({ x: d.rGrid, y: d.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2.2 } });
  if (d.truth) out.push({ x: d.rGrid, y: d.truth, mode: 'lines', name: 'Истинное (демо)', line: { color: '#9a5fb0', width: 2 } });
  return out;
}
function distLayout(logY) {
  return { xaxis: { type: 'log', title: 'r, µm' }, yaxis: { type: logY ? 'log' : 'linear', title: 'dV/dln r, µm³/cm³' } };
}
function coefTraces(d) {
  if (!d) return [];
  return [
    { x: d.labels, y: d.measured, mode: 'lines+markers', name: 'Измерено', line: { color: '#c0392b' }, marker: { color: '#c0392b' } },
    { x: d.labels, y: d.fit, mode: 'lines+markers', name: 'Восстановлено', line: { color: '#2e7d32' }, marker: { color: '#2e7d32' } },
  ];
}
function spectraToPanels(sp) {
  if (!sp || !sp.available) return [];
  return sp.panels.map(p => {
    const data = [];
    if (p.low && p.high) {
      data.push(bandTrace(p.wlNm, p.low, p.high, 'rgba(90,130,180,0.30)', 'огибающая'));
    }
    data.push({ x: p.wlNm, y: p.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2 } });
    if (p.meas.length) data.push({ x: p.meas.map(q => q.x), y: p.meas.map(q => q.y), mode: 'markers', name: 'Измерено', marker: { color: '#c0392b', size: 7 } });
    if (p.computed.length) data.push({ x: p.computed.map(q => q.x), y: p.computed.map(q => q.y), mode: 'markers', name: 'Расчёт', marker: { color: '#2b4a63', size: 7, symbol: 'square' } });
    // δ_l uses plotly's native <sub> markup; the depol title is an <h2> above
    // the chart, same as the other spectra panels (rendered with v-html).
    const isDepol = p.suffix === 'depol';
    const layout = {
      xaxis: { title: 'λ, нм' },
      yaxis: { title: isDepol ? 'δ<sub>l</sub>, %' : p.ylabel, type: p.sciY ? 'log' : 'linear' },
    };
    const title = isDepol ? 'Linear depolarization δ<sub>l</sub>(λ)' : p.title;
    return { title, data, layout };
  });
}

export default defineComponent({
  name: 'ResultsTabs',
  components: { PlotlyChart, JsonTab, BatchFileTab },
  setup() {
    const initialTab = (() => {
      const h = (typeof location !== 'undefined' ? location.hash : '').replace('#', '');
      return TABS.some(t => t[0] === h) ? h : (store.currentTab || 'dist');
    })();
    const tab = ref(initialTab);
    const err = ref('');

    // Distribution
    const logY = ref(false), showBest = ref(true), maxBest = ref(20), dist = ref(null);
    // Coefficients
    const coefLogY = ref(true), coef = ref(null);
    // Moments
    const moments = ref(null);
    // Depolarization
    const depol = ref(null);
    // Spectra
    const spectra = ref(null);
    // Ensemble
    const ensemble = ref(null), ensSel = ref(0), ensCurve = ref(null);
    // Diagnostics
    const diagModels = ref([]), diagM = ref(0), diagCond = ref(true), diag = ref(null);
    // Batch
    const batchTable = ref(null), batchSel = ref(0);
    const batchLogY = ref(false), batchCoefLogY = ref(true), batchShowBest = ref(true);
    const batchAlt = ref(null), batchSummary = ref(null);

    // A new run invalidates every previously shown result view.
    function clearResults() {
      dist.value = null; coef.value = null; moments.value = null;
      depol.value = null; spectra.value = null; ensemble.value = null;
      ensCurve.value = null; diag.value = null;
      batchTable.value = null; batchAlt.value = null; batchSummary.value = null;
      err.value = '';
    }
    watch(() => store.runStartKey, clearResults);
    watch(() => store.status.running, (now, prev) => { if (now && !prev) clearResults(); });

    // A finished run switches to its own results (single -> distribution,
    // batch -> batch tab), but never pulls the user out of an editor. The
    // trigger is the status text, not `running`: the worker clears `running`
    // before the session has drained the result, so switching on it would
    // show an empty tab.
    const EDITOR_TABS = ['json', 'batchfile'];
    watch(() => store.status.status, (s) => {
      const target = s === 'Расчёт завершён' ? 'dist' : (s === 'Batch завершён' ? 'batch' : '');
      if (!target || EDITOR_TABS.includes(tab.value)) return;
      if (tab.value !== target) select(target);
    });

    async function loadDist() {
      try { err.value = ''; dist.value = await api.getDistribution({ logY: logY.value, showBest: showBest.value, maxBest: maxBest.value }); }
      catch (e) { dist.value = null; err.value = e.message; }
    }
    async function loadCoef() {
      try { err.value = ''; coef.value = await api.getCoefficients(coefLogY.value); }
      catch (e) { coef.value = null; err.value = e.message; }
    }
    async function loadMoments() {
      try { err.value = ''; moments.value = await api.getMoments(); }
      catch (e) { moments.value = null; err.value = e.message; }
    }
    async function loadDepol() {
      try { err.value = ''; depol.value = await api.getDepol(); }
      catch (e) { depol.value = null; err.value = e.message; }
    }
    async function loadSpectra() {
      try { err.value = ''; spectra.value = await api.getSpectra(); }
      catch (e) { spectra.value = null; err.value = e.message; }
    }
    async function loadEnsCurve() {
      try { ensCurve.value = await api.getEnsembleCurve(ensSel.value); }
      catch (e) { ensCurve.value = null; }
    }
    async function loadEnsemble() {
      try {
        err.value = '';
        ensemble.value = await api.getEnsemble();
        if (ensemble.value && ensemble.value.n) {
          const shown = (ensemble.value.shown !== undefined && ensemble.value.shown !== null)
            ? ensemble.value.shown : ensemble.value.n;
          if (ensSel.value >= shown) ensSel.value = 0;
          await loadEnsCurve();
        }
      } catch (e) { ensemble.value = null; err.value = e.message; }
    }
    async function loadDiag() {
      try {
        err.value = '';
        if (!diagModels.value.length) diagModels.value = await api.getDiagnosticsModels();
        if (diagM.value >= diagModels.value.length) diagM.value = 0;
        diag.value = await api.getDiagnostics(diagM.value, diagCond.value);
      } catch (e) { diag.value = null; err.value = e.message; }
    }
    async function loadBatchAltitude() {
      try { batchAlt.value = await api.getBatchAltitude(batchSel.value, {
        logY: batchLogY.value, coefLogY: batchCoefLogY.value,
        showBest: batchShowBest.value, maxBest: maxBest.value }); }
      catch (e) { batchAlt.value = null; }
    }
    async function loadBatch() {
      try {
        err.value = '';
        batchTable.value = await api.getBatchTable();
        if (batchTable.value && batchTable.value.nAlt) {
          if (batchSel.value >= batchTable.value.nAlt) batchSel.value = 0;
          await loadBatchAltitude();
          batchSummary.value = await api.getBatchSummary();
        }
      } catch (e) { batchTable.value = null; err.value = e.message; }
    }

    async function loadTab(id) {
      if (id === 'dist') return loadDist();
      if (id === 'coef') return loadCoef();
      if (id === 'moments') return loadMoments();
      if (id === 'depol') return loadDepol();
      if (id === 'spectra') return loadSpectra();
      if (id === 'ensemble') return loadEnsemble();
      if (id === 'diag') return loadDiag();
      if (id === 'batch') return loadBatch();
      return undefined;
    }
    function select(id) {
      tab.value = id;
      store.currentTab = id;
      if (typeof history !== 'undefined') history.replaceState(null, '', '#' + id);
      loadTab(id);
    }
    function selectEns(i) { ensSel.value = i; loadEnsCurve(); }
    function selectBatch(i) { batchSel.value = i; loadBatchAltitude(); }
    function tabName(id) { const t = TABS.find(x => x[0] === id); return t ? t[1] : id; }

    async function promptPath(ep, def) {
      const base = (store.state.args && store.state.args.outDir) ? store.state.args.outDir + '/' : '';
      const p = await askText('Путь для сохранения на сервере:', base + def);
      if (!p) return;
      try {
        const r = await api.exportFile(ep, p);
        showAlert('Сохранено: ' + ((r && r.path) || p), 'Экспорт');
      } catch (e) { showAlert(e.message, 'Ошибка'); }
    }
    const expJson = () => promptPath('/api/export/json', 'result.json');
    const expSvg = () => promptPath('/api/export/plots', 'result.svg');
    const expReport = () => promptPath('/api/export/report', 'report.docx');
    const expBatchReport = () => promptPath('/api/export/batch-report', 'batch_report.docx');

    watch([logY, showBest, maxBest], () => { if (tab.value === 'dist') loadDist(); });
    watch(maxBest, () => { if (tab.value === 'batch') loadBatchAltitude(); });
    watch(coefLogY, () => { if (tab.value === 'coef') loadCoef(); });
    watch(ensSel, () => { if (tab.value === 'ensemble') loadEnsCurve(); });
    watch([diagM, diagCond], () => { if (tab.value === 'diag') loadDiag(); });
    watch([batchLogY, batchCoefLogY, batchShowBest], () => { if (tab.value === 'batch') loadBatchAltitude(); });
    watch(() => store.refreshKey, () => loadTab(tab.value));
    onMounted(() => loadTab(tab.value));

    // ---- computed views ----
    const distData = computed(() => distTraces(dist.value, logY.value));
    const distLayoutV = computed(() => distLayout(logY.value));
    const vcumData = computed(() => {
      const d = dist.value;
      if (!d || !d.vcum) return [];
      return [{ x: d.rGrid, y: d.vcum, mode: 'lines', name: 'V(r)', line: { color: '#2e7d32', width: 2 } }];
    });
    const vcumLayoutV = computed(() => ({ xaxis: { type: 'log', title: 'r, µm' }, yaxis: { title: 'V(r), µm³/cm³' } }));

    const coefData = computed(() => coefTraces(coef.value));
    const coefLayoutV = computed(() => ({ xaxis: { title: 'Канал' }, yaxis: { type: coefLogY.value ? 'log' : 'linear', title: 'Коэффициент' } }));
    const coefRows = computed(() => (coef.value ? coef.value.rows : []));

    const momentRows = computed(() => {
      const m = moments.value && moments.value.moments;
      if (!m) return [];
      return [
        ['Концентрация N, см⁻³', fmt(m.N)],
        ['Средний объём, µm³', fmt(m.volMean)],
        ['Объёмная концентрация, µm³/см³', fmt(m.volConc)],
        ['Эффективный радиус, µm', fmt(m.reff)],
        ['Покрытие, µm', `${fmt(m.rcovMin)} … ${fmt(m.rcovMax)}`],
        ['Доля покрытия', fmt(m.covFrac)],
        ['Средний m', mfmt(m.mRe, m.mIm)],
      ];
    });
    const modeRows = computed(() => {
      const d = moments.value;
      if (!d || !d.modes) return [];
      return ['fine', 'coarse', 'overall'].map(k => {
        const s = d.modes[k] || {};
        return { k, V: fmt(s.V), rm: fmt(s.rm), sigma: fmt(s.sigma), method: s.ok ? s.method : '—' };
      });
    });
    const momentsMix = computed(() => (moments.value && moments.value.sfracMix) ? moments.value : null);

    const depolData = computed(() => {
      const d = depol.value;
      if (!d) return [];
      return [
        { x: d.calcWl, y: d.calc, mode: 'lines+markers', name: 'Расчёт', line: { color: '#2e7d32' }, marker: { color: '#2e7d32' } },
        { x: d.measWl, y: d.meas, mode: 'markers', name: 'Измерено', marker: { color: '#c0392b', size: 7 } },
      ];
    });
    const depolLayoutV = { xaxis: { title: 'λ, нм' }, yaxis: { title: 'δ<sub>l</sub>, %' } };

    const spectraAvailable = computed(() => !!(spectra.value && spectra.value.available));
    const spectraPanels = computed(() => spectraToPanels(spectra.value));

    const ensRows = computed(() => (ensemble.value ? ensemble.value.rows : []));
    const ensInfo = computed(() => {
      const d = ensemble.value;
      if (!d) return '';
      const shown = (d.shown !== undefined && d.shown !== null) ? d.shown : d.n;
      return `Решений (best): ${shown} из ${d.n}; окон: ${d.nW}; m: ${d.nM}`;
    });
    const ensCurveData = computed(() => {
      const c = ensCurve.value;
      if (!c || c.error) return [];
      return [
        { x: c.rGrid, y: c.mean, mode: 'lines', name: 'Среднее', line: { color: '#2f6fb0', width: 2 } },
        { x: c.rGrid, y: c.curve, mode: 'lines', name: 'Решение', line: { color: '#c0392b', width: 1.8 } },
      ];
    });
    const ensCurveLayoutV = { xaxis: { type: 'log', title: 'r, µm' }, yaxis: { title: 'dV/dln r, µm³/cm³' } };

    const diagEmpty = computed(() => !diag.value || diag.value.empty);
    const diagData = computed(() => {
      const d = diag.value;
      if (!d || d.empty) return [];
      const n0 = d.r0.length, n1 = d.r1.length;
      const z = [];
      for (let i = 0; i < n1; ++i) { const row = []; for (let j = 0; j < n0; ++j) row.push(d.z[i * n0 + j]); z.push(row); }
      return [{ x: d.r0, y: d.r1, z, type: 'heatmap', colorscale: 'Viridis', zmin: d.lo, zmax: d.hi, colorbar: { title: diagCond.value ? 'log10 cond' : '||A||' } }];
    });
    const diagLayoutV = { xaxis: { type: 'log', title: 'r0, µm' }, yaxis: { type: 'log', title: 'r1, µm' } };

    const batchRows = computed(() => (batchTable.value ? batchTable.value.rows : []));
    const batchWithSfrac = computed(() => !!(batchTable.value && batchTable.value.withSfrac));
    const batchDistData = computed(() => (batchAlt.value ? distTraces(batchAlt.value.distribution, batchLogY.value) : []));
    const batchDistLayoutV = computed(() => distLayout(batchLogY.value));
    const batchCoefData = computed(() => (batchAlt.value ? coefTraces(batchAlt.value.coefficients) : []));
    const batchCoefLayoutV = computed(() => ({ xaxis: { title: 'Канал' }, yaxis: { type: batchCoefLogY.value ? 'log' : 'linear', title: 'Коэффициент' } }));
    const batchSpectraPanels = computed(() => (batchAlt.value ? spectraToPanels(batchAlt.value.spectra) : []));

    const batchSummaryPlots = computed(() => {
      const s = batchSummary.value;
      if (!s || !s.alt) return [];
      const alt = s.alt;
      const out = [];
      const vs = (title, xlabel, series, logX) => {
        out.push({
          heading: title,
          data: series.map(x => ({ x: x.values, y: alt, mode: 'lines+markers', name: x.name })),
          layout: { xaxis: { title: xlabel, type: logX ? 'log' : 'linear' }, yaxis: { title: 'H, м' } },
        });
      };
      vs('Средняя относительная ошибка, %', 'Err, %', [{ name: 'Err', values: s.errPct }], true);
      vs('Объёмная концентрация мод', 'V, µm³/см³', [{ name: 'V', values: s.V }, { name: 'Vc', values: s.Vc }, { name: 'Vf', values: s.Vf }], true);
      vs('Радиусы мод', 'r, µm', [{ name: 'rmf', values: s.rmf }, { name: 'rmc', values: s.rmc }, { name: 'reff', values: s.reff }], true);
      vs('Счётная концентрация', 'N, см⁻³', [{ name: 'N', values: s.Nc }], true);
      vs('Ширины логнормальных мод', 'σ', [{ name: 'σf', values: s.sigmaF }, { name: 'σc', values: s.sigmaC }, { name: 'σ', values: s.sigmaO }], false);
      if (s.S && s.S.length) vs('Лидарное отношение S = α/β', 'S, ср', s.S, true);
      if (s.dpol && s.dpol.length) vs('Линейная деполяризация δ<sub>l</sub>', 'δ<sub>l</sub>, %', s.dpol, false);
      if (s.sfrac) vs('Доля сфер по объёму', 'sfrac', [{ name: 'sfrac', values: s.sfrac.mean }, { name: 'низ', values: s.sfrac.low }, { name: 'верх', values: s.sfrac.high }], false);
      // Refractive index vs height: real part on the bottom X axis, |imag|
      // on the top X axis, sharing the height Y axis.
      if (batchRows.value.length) {
        const refrAlt = batchRows.value.map(r => r.alt);
        out.push({
          heading: 'Показатель преломления',
          data: [
            { x: batchRows.value.map(r => r.mRe), y: refrAlt, xaxis: 'x', yaxis: 'y', mode: 'lines+markers', name: 'Действительная часть' },
            { x: batchRows.value.map(r => Math.abs(r.mIm)), y: refrAlt, xaxis: 'x2', yaxis: 'y', mode: 'lines+markers', name: 'Мнимая часть' },
          ],
          layout: {
            margin: { l: 64, r: 22, t: 64, b: 64 },
            xaxis: { title: 'Действительная часть' },
            xaxis2: { title: 'Мнимая часть', overlaying: 'x', side: 'top', anchor: 'y' },
            yaxis: { title: 'H, м' },
          },
        });
      }
      return out;
    });

    return {
      store, TABS, tab, select, tabName, err, fmt, mfmt,
      logY, showBest, maxBest, distData, distLayoutV, vcumData, vcumLayoutV,
      expJson, expSvg, expReport,
      coefLogY, coefData, coefLayoutV, coefRows,
      momentRows, modeRows, momentsMix,
      depolData, depolLayoutV,
      spectraAvailable, spectraPanels,
      ensRows, ensInfo, ensSel, ensCurveData, ensCurveLayoutV, selectEns,
      diagModels, diagM, diagCond, diagEmpty, diagData, diagLayoutV,
      batchRows, batchWithSfrac, batchSel, selectBatch,
      batchLogY, batchCoefLogY, batchShowBest,
      batchAlt, batchDistData, batchDistLayoutV, batchCoefData, batchCoefLayoutV,
      batchSpectraPanels, batchSummaryPlots, expBatchReport,
    };
  },
  template: `
    <div id="tabs">
      <button v-for="t in TABS" :key="t[0]" :class="{ active: tab === t[0] }" @click="select(t[0])">{{ t[1] }}</button>
    </div>
    <div class="tab-body">
      <p v-if="err" class="muted">{{ err }}</p>

      <!-- Распределение -->
      <div v-if="tab === 'dist'">
        <div class="toolbar">
          <label><input type="checkbox" v-model="logY"> лог. шкала Y</label>
          <label><input type="checkbox" v-model="showBest"> показывать решения</label>
          <label>макс. кривых <input type="number" style="width:70px" v-model.number="maxBest"></label>
          <button @click="expJson">Экспорт JSON…</button>
          <button @click="expSvg">Экспорт SVG…</button>
          <button @click="expReport">Отчёт .docx/.odt…</button>
        </div>
        <p v-if="!distData.length" class="muted">Нет данных. Выполните расчёт.</p>
        <template v-if="distData.length">
          <plotly-chart :data="distData" :layout="distLayoutV"></plotly-chart>
          <plotly-chart v-if="vcumData.length" :data="vcumData" :layout="vcumLayoutV"></plotly-chart>
        </template>
      </div>

      <!-- Коэффициенты -->
      <div v-if="tab === 'coef'">
        <div class="toolbar"><label><input type="checkbox" v-model="coefLogY"> лог. шкала Y</label></div>
        <p v-if="!coefRows.length" class="muted">Нет данных. Выполните расчёт.</p>
        <plotly-chart v-if="coefRows.length" :data="coefData" :layout="coefLayoutV"></plotly-chart>
        <table v-if="coefRows.length">
          <thead><tr><th>Канал</th><th>Измерено</th><th>Восстановлено</th><th>Отн. ошибка, %</th></tr></thead>
          <tbody>
            <tr v-for="(r, i) in coefRows" :key="i"><td>{{ r.label }}</td><td>{{ fmt(r.measured) }}</td><td>{{ fmt(r.fit) }}</td><td>{{ fmt(r.relErr) }}</td></tr>
          </tbody>
        </table>
      </div>

      <!-- Моменты -->
      <div v-if="tab === 'moments'">
        <p v-if="!momentRows.length" class="muted">Нет данных. Выполните расчёт.</p>
        <template v-if="momentRows.length">
        <h2>Моменты</h2>
        <table><tbody>
          <tr v-for="(r, i) in momentRows" :key="i"><td>{{ r[0] }}</td><td>{{ r[1] }}</td></tr>
        </tbody></table>
        <h2>Логнормальные моды</h2>
        <table>
          <thead><tr><th>Мода</th><th>V, µm³/см³</th><th>r, µm</th><th>σ</th><th>Метод</th></tr></thead>
          <tbody><tr v-for="r in modeRows" :key="r.k"><td>{{ r.k }}</td><td>{{ r.V }}</td><td>{{ r.rm }}</td><td>{{ r.sigma }}</td><td>{{ r.method }}</td></tr></tbody>
        </table>
        </template>
        <p v-if="momentsMix">Доля сфер: {{ fmt(momentsMix.sfracNum) }} ({{ fmt(momentsMix.sfracNumLow) }} … {{ fmt(momentsMix.sfracNumHigh) }})</p>
      </div>

      <!-- δ_l -->
      <div v-if="tab === 'depol'">
        <p v-if="!depolData.length" class="muted">Нет данных. Выполните расчёт.</p>
        <plotly-chart v-if="depolData.length" :data="depolData" :layout="depolLayoutV"></plotly-chart>
      </div>

      <!-- Спектры -->
      <div v-if="tab === 'spectra'">
        <p v-if="!spectraAvailable" class="muted">Спектры не рассчитывались.</p>
        <template v-if="spectraAvailable">
          <div v-for="(p, i) in spectraPanels" :key="i">
            <h2 v-if="p.title" v-html="p.title"></h2>
            <plotly-chart :data="p.data" :layout="p.layout"></plotly-chart>
          </div>
        </template>
      </div>

      <!-- Ансамбль -->
      <div v-if="tab === 'ensemble'">
        <p v-if="!ensRows.length" class="muted">Нет данных. Выполните расчёт.</p>
        <template v-if="ensRows.length">
        <p>{{ ensInfo }}</p>
        <table>
          <thead><tr><th>#</th><th>m</th><th>r0</th><th>r1</th><th>deg/bins</th><th>γ</th><th>err</th><th>sfrac</th></tr></thead>
          <tbody>
            <tr v-for="r in ensRows" :key="r.i" :class="{ sel: r.i === ensSel }" @click="selectEns(r.i)">
              <td>{{ r.i + 1 }}</td><td>{{ mfmt(r.mRe, r.mIm) }}</td>
              <td>{{ fmt(r.r0) }}</td><td>{{ fmt(r.r1) }}</td><td>{{ r.degree }} / {{ r.bins }}</td>
              <td>{{ fmt(r.gamma) }}</td><td>{{ fmt(r.err) }}</td><td>{{ fmt(r.sfrac) }}</td>
            </tr>
          </tbody>
        </table>
        <plotly-chart :data="ensCurveData" :layout="ensCurveLayoutV"></plotly-chart>
        </template>
      </div>

      <!-- Диагностика -->
      <div v-if="tab === 'diag'">
        <div class="toolbar">
          <label>Модель m <select v-model.number="diagM">
            <option v-for="mo in diagModels" :key="mo.index" :value="mo.index">{{ mfmt(mo.mRe, mo.mIm) }}</option>
          </select></label>
          <label><input type="checkbox" v-model="diagCond"> cond (иначе ||A||)</label>
        </div>
        <p v-if="diagEmpty" class="muted">Нет данных диагностики.</p>
        <plotly-chart v-if="!diagEmpty" :data="diagData" :layout="diagLayoutV"></plotly-chart>
      </div>

      <!-- Batch -->
      <div v-if="tab === 'batch'">
        <div class="toolbar">
          <label><input type="checkbox" v-model="batchLogY"> лог. Y распределения</label>
          <label><input type="checkbox" v-model="batchCoefLogY"> лог. Y коэффициентов</label>
          <label><input type="checkbox" v-model="batchShowBest"> решения</label>
          <button @click="expBatchReport">Отчёт batch .docx/.odt…</button>
        </div>
        <p v-if="!batchRows.length" class="muted">Нет результата batch.</p>
        <table v-if="batchRows.length">
          <thead><tr><th>H, м</th><th>Err, %</th><th>V</th><th>Vc</th><th>Vf</th><th>N, см⁻³</th><th>reff</th><th>m</th><th v-if="batchWithSfrac">sfrac</th></tr></thead>
          <tbody>
            <tr v-for="(r, i) in batchRows" :key="i" :class="{ sel: i === batchSel }" @click="selectBatch(i)">
              <td>{{ fmt(r.alt) }}</td><td>{{ fmt(r.errPct) }}</td><td>{{ fmt(r.V) }}</td>
              <td>{{ fmt(r.Vc) }}</td><td>{{ fmt(r.Vf) }}</td><td>{{ fmt(r.Nc) }}</td><td>{{ fmt(r.reff) }}</td>
              <td>{{ mfmt(r.mRe, r.mIm) }}</td><td v-if="batchWithSfrac">{{ fmt(r.sfrac) }}</td>
            </tr>
          </tbody>
        </table>
        <template v-if="batchAlt && !batchAlt.error">
          <h2>Высота {{ fmt(batchAlt.alt) }} м</h2>
          <plotly-chart :data="batchDistData" :layout="batchDistLayoutV"></plotly-chart>
          <plotly-chart :data="batchCoefData" :layout="batchCoefLayoutV"></plotly-chart>
          <div v-for="(p, i) in batchSpectraPanels" :key="i">
            <h2 v-if="p.title" v-html="p.title"></h2>
            <plotly-chart :data="p.data" :layout="p.layout"></plotly-chart>
          </div>
        </template>
        <template v-if="batchSummaryPlots.length">
        <h2>Сводные профили</h2>
        <div v-for="(p, i) in batchSummaryPlots" :key="i">
          <h2 v-if="p.heading" v-html="p.heading"></h2>
          <plotly-chart :data="p.data" :layout="p.layout"></plotly-chart>
        </div>
        </template>
      </div>

      <!-- JSON / Batch-file editors (kept mounted to preserve unsaved text) -->
      <json-tab v-show="tab === 'json'"></json-tab>
      <batch-file-tab v-show="tab === 'batchfile'"></batch-file-tab>
    </div>`,
});
