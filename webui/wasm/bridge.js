// SPDX-License-Identifier: GPL-3.0-or-later
// Main-thread bridge to the WASM worker: replaces fetch() for the JSON API
// when the page is the browser-only (WASM) build (window.__CSOLVE_WASM).

let worker = null;
let seq = 0;
const pending = new Map();

function ensureWorker() {
  if (worker) return worker;
  worker = new Worker('wasm-worker.js');
  worker.onmessage = (e) => {
    const d = e.data || {};
    const resolve = pending.get(d.id);
    if (!resolve) return;
    pending.delete(d.id);
    resolve(d);
  };
  worker.onerror = (e) => {
    console.error('csolve wasm worker error:', (e && e.message) || e);
  };
  return worker;
}

function call(msg) {
  const w = ensureWorker();
  return new Promise((resolve, reject) => {
    const id = ++seq;
    pending.set(id, (d) => {
      if (d.ok) resolve(d);
      else reject(new Error(d.error || 'wasm bridge error'));
    });
    w.postMessage({ id, ...msg });
  });
}

function saveFile(file) {
  const blob = new Blob([file.bytes], { type: 'application/octet-stream' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = file.name;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 10000);
}

// Mirrors api() in api.js: returns parsed JSON, throws Error with the server
// message on HTTP >= 400.
export async function wasmApi(path, opt) {
  const method = (opt && opt.method) || 'GET';
  const body = opt && typeof opt.body === 'string' ? opt.body : '';
  const q = path.indexOf('?');
  const p = q < 0 ? path : path.slice(0, q);
  const query = q < 0 ? '' : path.slice(q + 1);
  const res = await call({ method, path: p, query, body });
  if (res.files) {
    for (const f of res.files) saveFile(f);
  }
  let j = null;
  try {
    j = JSON.parse(res.body);
  } catch (e) {
    /* not JSON */
  }
  if (res.status >= 400) {
    throw new Error((j && j.error) || res.body || 'HTTP ' + res.status);
  }
  return j;
}
