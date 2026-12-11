// SPDX-License-Identifier: GPL-3.0-or-later
// In-page dialogs for the Vue client. The native alert()/prompt() are
// intentionally not implemented by the webview library, so all user-facing
// messages go through these reactive helpers instead.

import { reactive } from './vue.esm-browser.prod.js';

export const dialogState = reactive({
  open: false,
  mode: 'alert',  // 'alert' | 'prompt'
  title: '',
  message: '',
  multiline: false,
  value: '',
  resolve: null,
});

function closeCurrent(value) {
  const resolve = dialogState.resolve;
  dialogState.open = false;
  dialogState.resolve = null;
  if (resolve) resolve(value);
}

export function showAlert(message, title = 'Сообщение', multiline = false) {
  closeCurrent(null);
  dialogState.open = true;
  dialogState.mode = 'alert';
  dialogState.title = title;
  dialogState.message = message == null ? '' : String(message);
  dialogState.multiline = multiline;
  dialogState.value = '';
}

export function askText(title, defaultValue = '') {
  closeCurrent(null);
  return new Promise((resolve) => {
    dialogState.open = true;
    dialogState.mode = 'prompt';
    dialogState.title = title;
    dialogState.message = '';
    dialogState.multiline = false;
    dialogState.value = defaultValue == null ? '' : String(defaultValue);
    dialogState.resolve = resolve;
  });
}

export function resolveDialog(ok) {
  const value = dialogState.mode === 'prompt'
    ? (ok ? dialogState.value : null)
    : undefined;
  closeCurrent(value);
}
