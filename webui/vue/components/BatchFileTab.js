// SPDX-License-Identifier: GPL-3.0-or-later
// "Batch-файл" tab: an always-visible text field (paste a batch file or load
// one from the local machine) plus a structured table (altitudes x channels x
// δ_l). Mirrors gui/app_views.cpp: drawBatchEditor().

import { defineComponent, ref, computed, onMounted } from '../vue.esm-browser.prod.js';
import { store } from '../store.js';
import * as api from '../api.js';
import { showAlert, askText } from '../dialog.js';

function fmt(x, d = 6) {
  if (x === null || x === undefined || (typeof x === 'number' && !isFinite(x))) return '—';
  if (typeof x !== 'number') return x;
  return Number(x.toPrecision(d)).toString();
}

// Trigger a client-side "save as" download (the file is written on the user's
// machine, not on the server).
function downloadText(text, filename) {
  const blob = new Blob([text], { type: 'text/plain;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
}

function baseName(path, fallback) {
  const p = (path || '').split('/').pop();
  return p || fallback;
}

export default defineComponent({
  name: 'BatchFileTab',
  setup() {
    const rawText = ref('');
    const err = ref('');
    const fileInput = ref(null);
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
        api.setBatch(coerceBatch())
          .then(() => refreshText())  // keep the text field in sync with the table
          .catch(e => { err.value = e.message; });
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

    async function refreshText() {
      try { const d = await api.getBatchText(); rawText.value = d.text || ''; }
      catch (e) { err.value = e.message; }
    }
    async function refresh() {
      try { await api.loadState(); } catch (e) { err.value = e.message; }
      await refreshText();
    }
    async function applyRaw() {
      try {
        const s = await api.parseBatchText(rawText.value);
        store.state = s;
        err.value = '';
      } catch (e) { err.value = e.message; }
    }
    function triggerFile() {
      if (fileInput.value) fileInput.value.click();
    }
    async function onFile(e) {
      const file = e.target.files && e.target.files[0];
      e.target.value = '';  // allow re-selecting the same file
      if (!file) return;
      try {
        rawText.value = await file.text();
        const s = await api.parseBatchText(rawText.value);
        store.state = s;
        err.value = '';
      } catch (ex) { err.value = ex.message; }
    }
    async function saveFile() {
      const name = await askText('Сохранить batch-профиль как:',
                                 baseName(store.state.batchPath, 'profile.txt'));
      if (!name) return;
      try {
        let text = rawText.value;
        if (!text) { const d = await api.getBatchText(); text = d.text || ''; }
        downloadText(text, name);
      } catch (e) { showAlert(e.message, 'Ошибка'); }
    }

    onMounted(refreshText);

    return {
      store, batch, nch, ndep, rawText, err, fileInput,
      schedule, chName, wlNm, addAlt, delAlt,
      refresh, applyRaw, triggerFile, onFile, saveFile, fmt,
    };
  },
  template: `
    <div>
      <div class="toolbar">
        <button @click="refresh">Обновить</button>
        <button @click="triggerFile">Загрузить файл…</button>
        <button @click="saveFile">Сохранить в файл…</button>
        <input ref="fileInput" type="file" accept=".txt,text/plain"
               style="display:none" @change="onFile">
      </div>
      <p v-if="err" class="muted">{{ err }}</p>

      <section class="block">
        <h3>Текст batch-профиля</h3>
        <div class="toolbar"><button @click="applyRaw">Применить текст</button></div>
        <textarea v-model="rawText"
                  placeholder="Вставьте содержимое batch-файла сюда или нажмите «Загрузить файл…»"></textarea>
      </section>

      <section class="block">
        <h3>Профиль</h3>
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
      </section>
    </div>`,
});
