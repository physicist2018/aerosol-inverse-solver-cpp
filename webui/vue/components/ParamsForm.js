// SPDX-License-Identifier: GPL-3.0-or-later
// Reactive parameters form (mirrors gui/app_views.cpp: drawParameters()).
// v-model for edits, v-if for conditional visibility, :disabled for the few
// fields the desktop disables. Changes are debounced to /api/args and
// /api/flags.

import { defineComponent, computed, watch } from '../vue.esm-browser.prod.js';
import { store } from '../store.js';
import * as api from '../api.js';
import { showAlert } from '../dialog.js';
import { openFile } from '../native.js';

const TYPES = ['sphere', 'spheroid', 'agglomerate', 'agglomerate-cs',
  'sphere+spheroid', 'sphere+agglomerate'];

const PARAMS = [
  { title: 'Таблицы', fields: [
    { k: 'type', l: 'Набор', t: 'select', o: TYPES },
    { k: 'tables', l: 'Каталог таблиц', t: 'text' },
    { k: 'tableExtrapolate', l: 'Экстраполяция таблиц', t: 'bool' },
    { k: 'tableRefWl', l: 'Опорная λ, µm', t: 'number' },
    { k: 'tableCback', l: 'Нормировка Cback', t: 'select', o: ['auto', 'dsigma', '4pi'] },
  ]},
  { title: 'Метод', fields: [
    { k: 'method', l: 'Метод', t: 'select', o: ['monotone', 'spline'] },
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
    { k: 'gammaSelect', l: 'Выбор γ', t: 'select', o: ['fixed', 'cv', 'err'] },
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
    { k: 'depolRatioCons', l: 'Ограничение δ_l', t: 'bool' },
    { k: 'depolRatioW', l: 'Вес δ_l', t: 'number', when: c => c.args.depolRatioCons },
    { k: 'depolRatioMode', l: 'Режим δ_l', t: 'select', o: ['func', 'rank'], when: c => c.args.depolRatioCons },
    { k: 'spectra', l: 'Спектры', t: 'bool' },
    { k: 'spectrumPoints', l: 'Точек спектра', t: 'int', when: c => c.args.spectra },
    { k: 'spectrumWlMin', l: 'λ min, нм', t: 'number', when: c => c.args.spectra },
    { k: 'spectrumWlMax', l: 'λ max, нм', t: 'number', when: c => c.args.spectra },
  ]},
  { title: 'Смесь sphere + X', when: c => isMixed(c.args.type), fields: [
    { k: 'sphereFracSet', l: 'Фиксировать долю сфер', t: 'bool' },
    { k: 'sphereFrac', l: 'Доля сфер', t: 'number', when: c => c.args.sphereFracSet },
    { k: 'sfracMin', l: 'sfrac min', t: 'number' },
    { k: 'sfracMax', l: 'sfrac max', t: 'number' },
    { k: 'nSfrac', l: 'n sfrac', t: 'int' },
  ]},
  { title: 'Выход', fields: [
    { k: 'outDir', l: 'Каталог результатов', t: 'text' },
    { k: 'plotFormat', l: 'Формат', t: 'select', o: ['pdf', 'png', 'svg'] },
    { k: 'plotBestLimit', l: 'Макс. кривых best', t: 'int' },
  ]},
  { title: 'Дополнительно', fields: [
    { k: 'dxMax', l: 'dx max', t: 'number' },
    { k: 'nrOut', l: 'Точек r на выходе', t: 'int' },
    { k: 'quadOrder', l: 'Порядок квадратуры', t: 'int' },
    { k: 'logSpan', l: 'log span', t: 'number' },
    { k: 'jobs', l: 'Потоки (0=авто)', t: 'int' },
    { k: 'nMIm', l: 'Точек Im (--nmim, 0=узлы)', t: 'int' },
    { k: 'mImStep', l: 'Шаг Im log (--mim-step)', t: 'number', hint: 'пусто = авто (--nmim)' },
  ]},
  { title: 'Демо', when: c => !c.batchMode && c.demo, fields: [
    { k: 'hasMReal', l: 'Истинное m.real', t: 'bool' },
    { k: 'mReal', l: 'm.real', t: 'number', when: c => c.args.hasMReal },
    { k: 'hasMImag', l: 'Истинное m.imag', t: 'bool' },
    { k: 'mImag', l: 'm.imag', t: 'number', when: c => c.args.hasMImag },
    { k: 'noise', l: 'Шум', t: 'number' },
    { k: 'seed', l: 'Seed', t: 'int' },
  ]},
];

const BATCH_FIELDS = [
  { k: 'batchThin', t: 'number' },
  { k: 'lidarRatioCons', t: 'bool' },
  { k: 'lidarRatioW', t: 'number' },
  { k: 'lidarRatioIter', t: 'int' },
  { k: 'noPlot', t: 'bool' },
];

const ALL_FIELDS = [...BATCH_FIELDS];
for (const sec of PARAMS) for (const f of sec.fields) ALL_FIELDS.push(f);

function isMixed(t) { return typeof t === 'string' && t.includes('+'); }

export default defineComponent({
  name: 'ParamsForm',
  setup() {
    function ctx() {
      return { args: store.state.args, demo: store.state.demo, batchMode: store.state.batchMode };
    }
    function showSection(sec) { return !sec.when || sec.when(ctx()); }
    function showField(f) { return !f.when || f.when(ctx()); }
    function isDisabled(f) { return !!(f.disabled && f.disabled(ctx())); }

    function applyRules() {
      const a = store.state.args;
      if (a.method === 'monotone') a.nonneg = true;
      if (!isMixed(a.type)) a.sphereFracSet = false;
      if (a.sphereFracSet) {
        const v = a.sphereFrac;
        if (v === '' || v === null || v === undefined || isNaN(parseFloat(v)))
          a.sphereFrac = 0.5;
      }
      if (store.state.batchReport) a.noPlot = false;
    }

    function coerceArgs() {
      const out = { ...store.state.args };
      for (const f of ALL_FIELDS) {
        const v = out[f.k];
        if (f.t === 'int') out[f.k] = (v === '' || v === null || v === undefined) ? 0 : parseInt(v, 10);
        else if (f.t === 'number') out[f.k] = (v === '' || v === null || v === undefined) ? null : parseFloat(v);
        else if (f.t === 'bool') out[f.k] = !!v;
      }
      return out;
    }

    let argsTimer = 0;
    let flagsTimer = 0;
    function scheduleArgs() {
      clearTimeout(argsTimer);
      argsTimer = setTimeout(() => {
        api.patchArgs(coerceArgs()).catch(e => console.error(e));
      }, 250);
    }
    function scheduleFlags() {
      clearTimeout(flagsTimer);
      flagsTimer = setTimeout(() => {
        api.patchFlags({
          demo: store.state.demo,
          batchMode: store.state.batchMode,
          batchReport: store.state.batchReport,
          batchReportOdt: store.state.batchReportOdt,
        }).catch(e => console.error(e));
      }, 200);
    }

    watch(() => store.state.args, () => { applyRules(); scheduleArgs(); }, { deep: true });
    watch(() => [store.state.demo, store.state.batchMode,
                 store.state.batchReport, store.state.batchReportOdt],
      () => { applyRules(); scheduleFlags(); });

    const measCount = computed(() => {
      const m = store.state.measurement;
      return m && m.channels ? m.channels.length : 0;
    });
    const batchCounts = computed(() => {
      const b = store.state.batch || {};
      const nAlt = (b.alt && b.alt.length) || 0;
      const nch = (b.channels && b.channels.length) || 0;
      const ndep = (b.depWl && b.depWl.length) || 0;
      return `${nAlt} / ${nch} / ${ndep}`;
    });

    async function loadJson() {
      try {
        const picked = await openFile('measurement', '.json,application/json');
        if (!picked) return;
        if (picked.path) {
          await api.loadMeasurement(picked.path);
        } else {
          const text = await picked.file.text();
          store.state = await api.parseMeasurementText(text);
        }
      } catch (e) { showAlert(e.message, 'Ошибка'); }
    }
    async function loadBatch() {
      try {
        const picked = await openFile('batch', '.txt,text/plain');
        if (!picked) return;
        if (picked.path) {
          await api.loadBatch(picked.path);
        } else {
          const text = await picked.file.text();
          store.state = await api.parseBatchText(text);
        }
      } catch (e) { showAlert(e.message, 'Ошибка'); }
    }

    return {
      store, PARAMS, measCount, batchCounts,
      showSection, showField, isDisabled, loadJson, loadBatch,
    };
  },
  template: `
    <div class="params">
      <section class="block">
        <h3>Режим</h3>
        <div class="row"><label>Режим</label>
          <select :value="store.state.batchMode ? '1' : '0'"
                  @change="store.state.batchMode = ($event.target.value === '1')">
            <option value="0">Одиночный</option>
            <option value="1">Batch</option>
          </select>
        </div>
      </section>

      <section v-if="!store.state.batchMode" class="block">
        <h3>Измерения</h3>
        <div class="row"><label>Данные</label><span>
          <label class="radio"><input type="radio" name="demomode" :checked="store.state.demo" @change="store.state.demo = true"> демо</label>
          <label class="radio"><input type="radio" name="demomode" :checked="!store.state.demo" @change="store.state.demo = false"> измерения</label>
        </span></div>
        <template v-if="!store.state.demo">
          <div class="row"><label>JSON</label><span class="muted">{{ store.state.jsonPath || '—' }}</span></div>
          <div class="row"><label>Каналов</label><span class="muted">{{ measCount }}</span></div>
          <button @click="loadJson">Загрузить JSON…</button>
        </template>
      </section>

      <section v-if="store.state.batchMode" class="block">
        <h3>Batch-профиль</h3>
        <div class="row"><label>Файл</label><span class="muted">{{ store.state.batchPath || '—' }}</span></div>
        <button @click="loadBatch">Загрузить batch…</button>
        <div class="row"><label>Результаты</label><span class="muted">{{ store.state.args.outDir || 'текущий каталог' }}</span></div>
        <div class="row"><label>Сглаживание по высоте, м</label>
          <input type="number" step="any" v-model="store.state.args.batchThin"></div>
        <div class="row"><label>Ограничение S = α/β по высоте</label>
          <input type="checkbox" v-model="store.state.args.lidarRatioCons"></div>
        <template v-if="store.state.args.lidarRatioCons">
          <div class="row"><label>Вес ограничения S</label>
            <input type="number" step="any" v-model="store.state.args.lidarRatioW"></div>
          <div class="row"><label>Итераций S</label>
            <input type="number" step="1" v-model="store.state.args.lidarRatioIter"></div>
        </template>
        <div class="row"><label>Писать графики в файлы</label>
          <input type="checkbox" :checked="!store.state.args.noPlot"
                 @change="store.state.args.noPlot = !$event.target.checked"></div>
        <div class="row"><label>Сохранять отчёт (.docx/.odt)</label>
          <input type="checkbox" v-model="store.state.batchReport"></div>
        <div class="row" v-if="store.state.batchReport"><label>Формат отчёта</label>
          <select :value="store.state.batchReportOdt ? '1' : '0'"
                  @change="store.state.batchReportOdt = ($event.target.value === '1')">
            <option value="0">.docx</option>
            <option value="1">.odt</option>
          </select></div>
        <div class="row"><label>Высот / каналов / δ_l</label>
          <span class="muted">{{ batchCounts }}</span></div>
      </section>

      <template v-for="sec in PARAMS" :key="sec.title">
        <section v-if="showSection(sec)" class="block">
          <h3>{{ sec.title }}</h3>
          <template v-for="f in sec.fields" :key="f.k">
            <div v-if="showField(f)" class="row">
              <label>{{ f.l }}</label>
              <input v-if="f.t === 'bool'" type="checkbox"
                     v-model="store.state.args[f.k]" :disabled="isDisabled(f)">
              <select v-else-if="f.t === 'select'"
                      v-model="store.state.args[f.k]" :disabled="isDisabled(f)">
                <option v-for="o in f.o" :key="o" :value="o">{{ o }}</option>
              </select>
              <input v-else :type="f.t === 'text' ? 'text' : 'number'"
                     :step="f.t === 'int' ? '1' : 'any'"
                     v-model="store.state.args[f.k]" :disabled="isDisabled(f)">
            </div>
          </template>
        </section>
      </template>
    </div>`,
});
