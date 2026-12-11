// SPDX-License-Identifier: GPL-3.0-or-later
// Progress bar + log view (mirrors the desktop "Лог" window).

import { defineComponent, computed, watch, nextTick, ref } from '../vue.esm-browser.prod.js';
import { store } from '../store.js';
import * as api from '../api.js';

export default defineComponent({
  name: 'LogPanel',
  setup() {
    const box = ref(null);
    const pct = computed(() => {
      const f = store.status.fraction;
      return f >= 0 ? Math.round(f * 100) : null;
    });
    const progressText = computed(() => {
      const s = store.status;
      if (s.running) {
        const p = pct.value !== null ? ' — ' + pct.value + '%' : '';
        return `${s.stage || ''}${p} ${s.message || ''}`.trim();
      }
      return s.status || 'Готово';
    });
    watch(() => store.log.length, async () => {
      await nextTick();
      if (box.value && store.logAutoScroll) box.value.scrollTop = box.value.scrollHeight;
    });
    function clearLog() { api.clearLog().catch(() => {}); }
    return { store, box, pct, progressText, clearLog };
  },
  template: `
    <div class="logpanel">
      <div class="progress">
        <div class="progress-bar" :style="{ width: (pct === null ? 100 : pct) + '%', opacity: pct === null ? 0.25 : 1 }"></div>
        <span class="progress-text">{{ progressText }}</span>
        <span class="spacer"></span>
        <label class="logopt"><input type="checkbox" v-model="store.logAutoScroll"> автопрокрутка</label>
        <button @click="clearLog">Очистить</button>
      </div>
      <div class="log" ref="box">
        <div v-for="(ln, i) in store.log" :key="i" :class="{ 'log-warn': ln.warning }">{{ ln.text }}</div>
      </div>
    </div>`,
});
