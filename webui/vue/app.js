// SPDX-License-Identifier: GPL-3.0-or-later
// csolve web UI — Vue 3 ESM build (no bundler). Stage 1: application shell,
// reactive store, polling, PlotlyChart and the Distribution tab.

import { createApp, defineComponent, computed, onMounted, onBeforeUnmount } from './vue.esm-browser.prod.js';
import { store } from './store.js';
import * as api from './api.js';
import LogPanel from './components/LogPanel.js';
import ResultsTabs from './components/ResultsTabs.js';
import ParamsForm from './components/ParamsForm.js';
import DialogHost from './components/DialogHost.js';
import { showAlert } from './dialog.js';

const App = defineComponent({
  name: 'App',
  components: { LogPanel, ResultsTabs, ParamsForm, DialogHost },
  setup() {
    let statusTimer = 0;
    let logTimer = 0;

    onMounted(async () => {
      try { await api.loadState(); } catch (e) { /* ignore */ }
      try { await api.pollStatus(); } catch (e) { /* ignore */ }
      try { await api.pollLog(); } catch (e) { /* ignore */ }
      statusTimer = setInterval(() => { api.pollStatus().catch(() => {}); }, 500);
      logTimer = setInterval(() => { api.pollLog().catch(() => {}); }, 600);
    });
    onBeforeUnmount(() => {
      clearInterval(statusTimer);
      clearInterval(logTimer);
    });

    function run() {
      api.startRun(store.state.batchMode)
        .then(() => { store.runStartKey++; })
        .catch(e => showAlert(e.message, 'Ошибка'));
    }
    function cancel() { api.cancelRun().catch(() => {}); }
    async function about() {
      try {
        const a = await api.getAbout();
        showAlert(`${a.title}\n\n${a.author}\n${a.institute}\n\n${a.note}`, 'О программе', true);
      } catch (e) { showAlert(e.message, 'Ошибка'); }
    }

    const runLabel = computed(() =>
      store.state.batchMode ? 'Запустить batch-расчёт' : 'Запустить расчёт');
    const threadsText = computed(() => {
      const t = store.status.threads;
      if (!t) return '';
      const a = store.status.activeWorkers || 0;
      return 'Потоки: ' + a + ' из ' + t +
        (store.state.args.jobs === 0 ? '(авто)' : '');
    });

    const memoryText = computed(() => {
      const m = store.status.memory;
      return m ? 'Память: ' + (m / 1048576).toFixed(1) + ' МБ' : '';
    });
    return { store, run, runLabel, cancel, about, memoryText, threadsText };
  },
  template: `
    <div id="app-root">
      <header id="menubar">
        <span class="brand">Aerosol Inverse Solver</span>
        <button @click="run" :disabled="store.status.running"
                :title="'Текущий режим: ' + (store.state.batchMode ? 'Batch' : 'одиночный')">{{ runLabel }}</button>
        <button @click="cancel" :disabled="!store.status.running">Отмена</button>
        <span id="status">{{ store.status.status }}</span>
        <span class="spacer"></span>
        <span id="threads" title="Активных/всего рабочих потоков решателя; 0 в настройках = авто">{{ threadsText }}</span>
        <span id="memory">{{ memoryText }}</span>
        <button @click="about">О программе</button>
      </header>
      <main>
        <aside id="left">
          <params-form></params-form>
        </aside>
        <section id="center">
          <results-tabs></results-tabs>
        </section>
      </main>
      <log-panel></log-panel>
      <dialog-host></dialog-host>
    </div>`,
});

async function boot() {
  await new Promise((resolve) => {
    let n = 0;
    const t = setInterval(() => {
      if (window.Plotly || ++n > 120) { clearInterval(t); resolve(); }
    }, 100);
  });
  createApp(App).mount('#app');
}

boot();
