// SPDX-License-Identifier: GPL-3.0-or-later
// "JSON измерений" tab: structured editor (true m, channels, δ_l) plus a raw
// text mode. Mirrors gui/app_views.cpp: drawJsonEditor(). Edits are posted to
// /api/measurement with a short debounce; turning raw mode off applies the text
// (like applyJsonText in the desktop app).

import { defineComponent, ref, computed } from '../vue.esm-browser.prod.js';
import { store } from '../store.js';
import * as api from '../api.js';

export default defineComponent({
  name: 'JsonTab',
  setup() {
    const raw = ref(false);
    const rawText = ref('');
    const err = ref('');
    const meas = computed(() => store.state.measurement);

    const num = (v) => { const x = parseFloat(v); return isNaN(x) ? 0 : x; };
    function coerce() {
      const m = store.state.measurement;
      return {
        channels: (m.channels || []).map(c => ({ kind: c.kind, wlUm: num(c.wlUm), g1: num(c.g1) })),
        depolarization: (m.depolarization || []).map(d => ({ wlUm: num(d.wlUm), val: num(d.val) })),
        hasMRe: !!m.hasMRe, mRe: num(m.mRe),
        hasMIm: !!m.hasMIm, mIm: num(m.mIm),
      };
    }

    let timer = 0;
    function schedule() {
      clearTimeout(timer);
      timer = setTimeout(() => {
        api.setMeasurement(coerce())
          .then(s => { if (s && typeof s.demo === 'boolean') store.state.demo = s.demo; })
          .catch(e => { err.value = e.message; });
      }, 300);
    }

    function wlNm(ch) { const x = ch.wlUm; return (x === '' || x === null || x === undefined || isNaN(x)) ? '' : x * 1e3; }
    function setWl(ch, e) { const x = parseFloat(e.target.value); ch.wlUm = isNaN(x) ? 0 : x * 1e-3; schedule(); }
    function depWlNm(p) { return wlNm(p); }
    function setDepWl(p, e) { const x = parseFloat(e.target.value); p.wlUm = isNaN(x) ? 0 : x * 1e-3; schedule(); }

    function addCh(kind) {
      store.state.measurement.channels.push({ kind, wlUm: 0.532, g1: kind === 'beta' ? 1e-4 : 3e-4 });
      schedule();
    }
    function delCh(i) { store.state.measurement.channels.splice(i, 1); schedule(); }
    function addDep() { store.state.measurement.depolarization.push({ wlUm: 0.532, val: 0 }); schedule(); }
    function delDep(i) { store.state.measurement.depolarization.splice(i, 1); schedule(); }

    async function refreshRaw() {
      try { const d = await api.getMeasurementJsonText(); rawText.value = d.text; }
      catch (e) { err.value = e.message; }
    }
    async function refresh() {
      // Structured: re-sync from the server; raw: reload the canonical text.
      if (raw.value) { await refreshRaw(); return; }
      try { await api.loadState(); } catch (e) { err.value = e.message; }
    }
    async function applyRaw() {
      try { const s = await api.parseMeasurementText(rawText.value); store.state = s; }
      catch (e) { err.value = e.message; }
    }
    async function toggleRaw(e) {
      const on = e.target.checked;
      if (on) { raw.value = true; await refreshRaw(); return; }
      // Turning raw off applies the text first (desktop behaviour).
      try { const s = await api.parseMeasurementText(rawText.value); store.state = s; }
      catch (e2) { err.value = e2.message; }
      raw.value = false;
    }
    async function loadFile() {
      const p = prompt('Путь к JSON измерений на сервере:', store.state.jsonPath || 'measurements.json');
      if (!p) return;
      try { await api.loadMeasurement(p); if (raw.value) await refreshRaw(); }
      catch (e) { alert(e.message); }
    }
    async function saveFile() {
      const p = prompt('Сохранить JSON в файл:', store.state.jsonPath || 'measurements.json');
      if (!p) return;
      try {
        if (raw.value) { const s = await api.parseMeasurementText(rawText.value); store.state = s; }
        await api.saveMeasurementPath(p);
        alert('JSON сохранён: ' + p);
      } catch (e) { alert(e.message); }
    }

    return {
      store, meas, raw, rawText, err,
      schedule, wlNm, setWl, depWlNm, setDepWl,
      addCh, delCh, addDep, delDep,
      refresh, applyRaw, toggleRaw, loadFile, saveFile,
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
        <section class="block">
          <h3>Истинный показатель преломления (справка)</h3>
          <div class="row"><label>m.real</label>
            <input type="checkbox" v-model="meas.hasMRe" @change="schedule">
            <input type="number" step="any" style="width:120px" v-model="meas.mRe" @change="schedule">
          </div>
          <div class="row"><label>m.imag</label>
            <input type="checkbox" v-model="meas.hasMIm" @change="schedule">
            <input type="number" step="any" style="width:120px" v-model="meas.mIm" @change="schedule">
          </div>
        </section>

        <section class="block">
          <h3>Каналы</h3>
          <table>
            <thead><tr><th>Тип</th><th>λ, нм</th><th>Коэф.</th><th></th></tr></thead>
            <tbody>
              <tr v-for="(ch, i) in meas.channels" :key="i">
                <td><select v-model="ch.kind" @change="schedule">
                  <option value="beta">β</option><option value="alpha">α</option>
                </select></td>
                <td><input type="number" step="any" style="width:100px" :value="wlNm(ch)" @input="setWl(ch, $event)"></td>
                <td><input type="number" step="any" style="width:120px" v-model="ch.g1" @change="schedule"></td>
                <td><button @click="delCh(i)">×</button></td>
              </tr>
            </tbody>
          </table>
          <button @click="addCh('beta')">+ β</button>
          <button @click="addCh('alpha')">+ α</button>
        </section>

        <section class="block">
          <h3>Деполяризация δ_l</h3>
          <table>
            <thead><tr><th>λ, нм</th><th>δ_l, %</th><th></th></tr></thead>
            <tbody>
              <tr v-for="(p, i) in meas.depolarization" :key="i">
                <td><input type="number" step="any" style="width:100px" :value="depWlNm(p)" @input="setDepWl(p, $event)"></td>
                <td><input type="number" step="any" style="width:100px" v-model="p.val" @change="schedule"></td>
                <td><button @click="delDep(i)">×</button></td>
              </tr>
            </tbody>
          </table>
          <button @click="addDep">+ δ_l</button>
        </section>
      </template>
    </div>`,
});
