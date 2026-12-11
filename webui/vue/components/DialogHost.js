// SPDX-License-Identifier: GPL-3.0-or-later
// Modal host for showAlert()/askText(). Mounted once by App.

import { defineComponent, ref, watch, nextTick } from '../vue.esm-browser.prod.js';
import { dialogState, resolveDialog } from '../dialog.js';

export default defineComponent({
  name: 'DialogHost',
  setup() {
    const input = ref(null);

    function ok() { resolveDialog(true); }
    function cancel() { resolveDialog(false); }

    watch(() => dialogState.open, async (open) => {
      if (open && dialogState.mode === 'prompt') {
        await nextTick();
        if (input.value) {
          input.value.focus();
          input.value.select();
        }
      }
    });

    return { state: dialogState, input, ok, cancel };
  },
  template: `
    <div v-if="state.open" class="dialog-overlay" @click.self="cancel">
      <div class="dialog" role="dialog" aria-modal="true">
        <h2>{{ state.title }}</h2>
        <pre v-if="state.multiline" class="dialog-text">{{ state.message }}</pre>
        <p v-else-if="state.message" class="dialog-text">{{ state.message }}</p>
        <input v-if="state.mode === 'prompt'" ref="input" v-model="state.value"
               @keydown.enter.prevent="ok" @keydown.esc.prevent="cancel">
        <div class="dialog-actions">
          <button v-if="state.mode === 'prompt'" @click="cancel">Отмена</button>
          <button @click="ok">ОК</button>
        </div>
      </div>
    </div>`,
});
