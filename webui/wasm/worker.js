// SPDX-License-Identifier: GPL-3.0-or-later
// RPC worker for the browser-only (WASM) build: instantiates the csolve-wasm
// module once, mounts the persistent filesystem and serves API calls from the
// page. The API contract is the same JSON API as csolve-web (api_dispatch.cpp).

importScripts('csolve-wasm.js');

const PERSIST_DIR = '/persist';
const CONFIG_DIR = '/persist/csolve-gui';

const moduleReady = createCsolve({
  // Pthread workers load this script (csolve-wasm.js) directly. Inside a Web
  // Worker self.location points to the loader script, so the module URL must
  // be passed explicitly.
  mainScriptUrlOrBlob: new URL('csolve-wasm.js', self.location.href).href,
});

let ready = null;
function init() {
  if (!ready) {
    ready = moduleReady.then(async (m) => {
      await m.csolvePersistMount(PERSIST_DIR);
      m.setConfigDir(CONFIG_DIR);
      return m;
    });
  }
  return ready;
}

function normPath(p) {
  if (!p) return p;
  return p.charAt(0) === '/' ? p : '/' + p;
}

// Reads files the export endpoints wrote into MEMFS so the page can download
// them. Returns [{name, bytes}] with fresh buffers (transferable).
function readFiles(m, paths) {
  const files = [];
  for (const p of paths) {
    if (!p) continue;
    const raw = m.csolveReadFile(normPath(p));
    if (!raw) continue;
    const copy = new Uint8Array(raw.length);
    copy.set(raw);
    files.push({ name: p.split('/').pop(), bytes: copy });
  }
  return files;
}

self.onmessage = async (e) => {
  const { id, method, path, query, body } = e.data || {};
  try {
    const m = await init();
    const r = m.call(method || 'GET', path || '', query || '', body || '');
    const payload = {
      id,
      ok: true,
      status: r.status,
      contentType: r.contentType,
      body: r.body,
    };
    const transfers = [];
    if (method === 'POST' && typeof path === 'string' &&
        path.startsWith('/api/export/') && r.status === 200) {
      let paths = [];
      try {
        const j = JSON.parse(r.body);
        if (Array.isArray(j.files) && j.files.length) paths = j.files;
        else if (j.path) paths = [j.path];
      } catch (err) {
        paths = [];
      }
      const files = readFiles(m, paths);
      for (const f of files) transfers.push(f.bytes.buffer);
      if (files.length) payload.files = files;
    }
    if (method === 'POST') {
      try {
        await m.csolvePersistSync();
      } catch (err) {
        /* persistence is best-effort */
      }
    }
    self.postMessage(payload, transfers);
  } catch (err) {
    self.postMessage({ id, ok: false, error: String((err && err.message) || err) });
  }
};
