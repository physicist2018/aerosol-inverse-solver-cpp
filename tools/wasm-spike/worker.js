// SPDX-License-Identifier: GPL-3.0-or-later
// Spike loader worker: loads the Embind module and serves RPC messages.
//
// The module is built with -pthread and -sPTHREAD_POOL_SIZE: its pthread
// workers are created during module init (see docs/wasm-spike.md, "Pthreads
// in a Web Worker"); creating them lazily while the module's main runtime
// thread is blocked in Atomics.wait deadlocks in Chromium.
importScripts('csolve-spike.js');

let ready = null;
function init() {
  if (!ready) {
    ready = createCsolve({
      // Pthread workers load this script (csolve-spike.js) directly. Inside a
      // Web Worker self.location points to the loader script, so the module
      // URL must be passed explicitly.
      mainScriptUrlOrBlob: new URL('csolve-spike.js', self.location.href).href,
    });
  }
  return ready;
}

self.onmessage = async (e) => {
  const { id, type } = e.data || {};
  try {
    if (type === 'ping') {
      self.postMessage({ id, ok: true, result: 'pong' });
    } else if (type === 'persistTest') {
      const m = await init();
      await m.csolvePersistMount('/persist');
      const r = await m.csolvePersistProbe('/persist/state.txt', e.data.value || 'hello');
      self.postMessage({ id, ok: true, result: r });
    } else if (type === 'runDemo') {
      const m = await init();
      const t0 = performance.now();
      const res = JSON.parse(m.runDemoJobs(Number(e.data.jobs) | 0));
      self.postMessage({ id, ok: true, result: res, wallMs: performance.now() - t0 });
    } else {
      self.postMessage({ id, ok: false, error: 'unknown type: ' + type });
    }
  } catch (err) {
    self.postMessage({ id, ok: false, error: String((err && err.stack) || err) });
  }
};
