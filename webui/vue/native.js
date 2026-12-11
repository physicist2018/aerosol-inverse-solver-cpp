// SPDX-License-Identifier: GPL-3.0-or-later
// Native file dialogs. csolve-webview exposes synchronous webview bindings
// (csolve_open_* / csolve_save_*); in a normal browser we fall back to the
// standard <input type=file>, File System Access API or a download.

function bound(name) {
  return typeof window[name] === 'function' ? window[name] : null;
}

export function hasNativeDialogs() {
  return !!bound('csolve_open_batch') && !!bound('csolve_save_batch');
}

async function nativeOpen(kind) {
  const fn = bound(kind === 'batch' ? 'csolve_open_batch' : 'csolve_open_measurement');
  if (!fn) return undefined;
  try {
    const path = await fn();
    return path ? String(path) : null;
  } catch (e) {
    return undefined;
  }
}

async function nativeSaveText(kind, defaultName, text) {
  const fn = bound(kind === 'batch' ? 'csolve_save_batch' : 'csolve_save_measurement');
  if (!fn) return undefined;
  try {
    const path = await fn(defaultName, text);
    return path ? String(path) : null;
  } catch (e) {
    return undefined;
  }
}

function pickFile(accept) {
  return new Promise((resolve) => {
    const input = document.createElement('input');
    input.type = 'file';
    input.accept = accept || '';
    input.style.display = 'none';
    document.body.appendChild(input);

    let settled = false;
    const done = (file) => {
      if (settled) return;
      settled = true;
      input.remove();
      resolve(file);
    };
    input.addEventListener('change', () => {
      done(input.files && input.files.length ? input.files[0] : null);
    });
    input.addEventListener('cancel', () => done(null));
    input.click();
  });
}

function downloadText(text, filename, mime) {
  const blob = new Blob([text], { type: mime });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
}

async function browserSaveText(kind, defaultName, text) {
  const mime = kind === 'batch' ? 'text/plain;charset=utf-8'
                                : 'application/json;charset=utf-8';
  const ext = kind === 'batch' ? '.txt' : '.json';
  if (typeof window.showSaveFilePicker === 'function') {
    try {
      const handle = await window.showSaveFilePicker({
        suggestedName: defaultName,
        types: [{
          description: kind === 'batch' ? 'Batch profile' : 'JSON',
          accept: { [mime.split(';')[0]]: [ext] },
        }],
      });
      const writable = await handle.createWritable();
      await writable.write(text);
      await writable.close();
      return true;
    } catch (e) {
      if (e && e.name === 'AbortError') return false;
    }
  }
  downloadText(text, defaultName, mime);
  return true;
}

// Returns { path } (native dialog), { file } (browser picker) or null.
export async function openFile(kind, accept) {
  const path = await nativeOpen(kind);
  if (path !== undefined) return path ? { path } : null;
  const file = await pickFile(accept);
  return file ? { file } : null;
}

// Shows a native save dialog when available; returns true when saved.
export async function saveTextFile(kind, defaultName, text) {
  const native = await nativeSaveText(kind, defaultName, text);
  if (native !== undefined) return !!native;
  return browserSaveText(kind, defaultName, text);
}
