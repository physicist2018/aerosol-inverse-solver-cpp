// SPDX-License-Identifier: GPL-3.0-or-later
// "Batch-файл" tab: structured table (altitudes x channels x δ_l) plus a raw
// text mode. Mirrors gui/app_views.cpp: drawBatchEditor().

import { defineComponent, ref, computed } from '../vue.esm-browser.prod.js';
import { store } from '../store.js';
import * as api from '../api.js';

function fmt(x, d = 6) {
  if (x === null || x === undefined || (typeof x === 'number' && !isFinite(x))) return '—';
  if (typeof x !== 'number') return x;
  return Number(x.toPrecision(d)).toString();
}

export default defineComponent({
  name: 'BatchFileTab',
  setup() {
    const raw = ref(false);
    const rawText = ref('');
    const err = ref('');
    const batch = computed(() => store.state.batch);
    const nch = computed(() => (store.state.batch.channels || []).length);
    const ndep = computed(() => (store.state.batch.depWl || []).length);

    const num = (v) => { const x = parseFloat(v); return isNaN(x) ? 0 : x; };
    function coerceBatch() {
      const b = store.state.batch;
      return {
        channels: (b.channels || []).map(c => ({ kind: c.kind, wlUm: num(c.wlUm), name: c.name || '' })),
        alt: (b.alt || []).map(num),
        data: (b.data || []).map(num),
        depWl: (b.depWl || []).map(num),
        dep: (b.dep || []).map(num),
      };
    }

    let timer = 0;
    function schedule() {
      clearTimeout(timer);
      timer = setTimeout(() => {
        api.setBatch(coerceBatch()).catch(e => { err.value = e.message; });
      }, 300);
    }

    function chName(c) {
      return c.name || ((c.kind === 'beta' ? 'β' : 'α') + ' ' + fmt(c.wlUm * 1e3));
    }
    function wlNm(v) { return (v === '' || v === null || v === undefined || isNaN(v)) ? '' : v * 1e3; }

    function addAlt() {
      const b = store.state.batch;
      b.alt.push(0);
      for (let j = 0; j < nch.value; ++j) b.data.push(0);
      for (let j = 0; j < ndep.value; ++j) b.dep.push(0);
      schedule();
    }
    function delAlt() {
      const b = store.state.batch;
      if (!b.alt.length) return;
      b.alt.pop();
      for (let j = 0; j < nch.value; ++j) b.data.pop();
      for (let j = 0; j < ndep.value; ++j) b.dep.pop();
      schedule();
    }

    async function refreshRaw() {
      try { const d = await api.getBatchText(); rawText.value = d.text || ''; }
      catch (e) { err.value = e.message; }
    }
    async function refresh() {
      if (raw.value) { await refreshRaw(); return; }
      try { await api.loadState(); } catch (e) { err.value = e.message; }
    }
    async function applyRaw() {
      try { const s = await api.parseBatchText(rawText.value); store.state = s; }
      catch (e) { err.value = e.message; }
    }
    async function toggleRaw(e) {
      const on = e.target.checked;
      if (on) { raw.value = true; await refreshRaw(); return; }
      try { const s = await api.parseBatchText(rawText.value); store.state = s; }
      catch (e2) { err.value = e2.message; }
      raw.value = false;
    }
    async function loadFile() {
      const p = prompt('Путь к batch-профилю на сервере:', store.state.batchPath || 'profile.txt');
      if (!p) return;
      try { await api.loadBatch(p); if (raw.value) await refreshRaw(); }
      catch (e) { alert(e.message); }
    }
    async function saveFile() {
      const p = prompt('Сохранить batch-профиль в файл:', store.state.batchPath || 'profile.txt');
      if (!p) return;
      try {
        if (raw.value) { const s = await api.parseBatchText(rawText.value); store.state = s; }
        await api.saveBatchPath(p);
        alert('Batch сохранён: ' + p);
      } catch (e) { alert(e.message); }
    }

    return {
      store, batch, nch, ndep, raw, rawText, err,
      schedule, chName, wlNm, addAlt, delAlt,
      refresh, applyRaw, toggleRaw, loadFile, saveFile, fmt,
    };
  },
  template: `
    <div>
      <div class="toolbar">
        <button @click="refresh">Обновить</button>
        <button @click="loadFile">Загрузить файл…</button>
        <button @click="saveFile">Сохранить в файл…</button>
        <label><input type="checkbox" :checked="raw" @change="toggleRaw"> Текстовый режим</label>
      </div>
      <p v-if="err" class="muted">{{ err }}</p>

      <template v-if="raw">
        <div class="toolbar"><button @click="applyRaw">Применить текст</button></div>
        <textarea v-model="rawText"></textarea>
      </template>

      <template v-else>
        <table>
          <thead>
            <tr>
              <th>H, м</th>
              <th v-for="(c, j) in batch.channels" :key="'c' + j">{{ chName(c) }}</th>
              <th v-for="(w, j) in batch.depWl" :key="'d' + j">dep {{ fmt(wlNm(w)) }}</th>
            </tr>
          </thead>
          <tbody>
            <tr v-if="!batch.alt.length"><td :colspan="1 + nch + ndep" class="muted">Профиль не загружен</td></tr>
            <tr v-for="(a, i) in batch.alt" :key="'row' + i">
              <td><input type="number" step="any" style="width:90px" v-model="batch.alt[i]" @change="schedule"></td>
              <td v-for="(c, j) in batch.channels" :key="'v' + j">
                <input type="number" step="any" style="width:100px" v-model="batch.data[i * nch + j]" @change="schedule">
              </td>
              <td v-for="(w, j) in batch.depWl" :key="'p' + j">
                <input type="number" step="any" style="width:90px" v-model="batch.dep[i * ndep + j]" @change="schedule">
              </td>
            </tr>
          </tbody>
        </table>
        <button @click="addAlt">+ высота</button>
        <button @click="delAlt">- высота</button>
      </template>
    </div>`,
});
