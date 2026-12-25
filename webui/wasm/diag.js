// SPDX-License-Identifier: GPL-3.0-or-later
// diag.js — single-file diagnostics for the WASM page.
//
// Usage: open the page, open DevTools → Console, paste the import line:
//   await import('/diag.js'); diag.install();
// Then reload the page (Ctrl+R) and the helper collects:
//   - console.error events
//   - page errors / unhandled rejections
//   - fetch() calls (URL, method, status or error)
//   - Worker constructions (URL, error events)
//   - crossOriginIsolated, __CSOLVE_WASM, SW registration state
// After reload, call:
//   JSON.stringify(diag.dump(), null, 2)
//
// This file is intentionally NOT in the production bundle — it's loaded
// only by pasting the URL in DevTools. Add /webui/wasm/diag.js to the
// csolve-wasm-web copy list so it ships to GitHub Pages.

const w = self;
const state = {
  consoleErrors: [],
  pageErrors: [],
  rejections: [],
  fetches: [],
  workers: [],
  readyState: null,
  csolveWasm: null,
  crossOriginIsolated: null,
  swReg: null,
  appMounted: false,
  appText: '',
};

function snapshot() {
  state.csolveWasm = w.__CSOLVE_WASM === true;
  state.crossOriginIsolated = w.crossOriginIsolated === true;
  state.readyState = w.document && w.document.readyState;
  const root = w.document && (w.document.querySelector('#app-root') || w.document.querySelector('#app'));
  state.appMounted = !!(root && root.children.length);
  state.appText = (root && root.textContent || '').slice(0, 400);
  return state;
}

function install() {
  if (w.__diagInstalled) { console.log('[diag] already installed'); return; }
  w.__diagInstalled = true;

  // 1. console.error capture
  const origErr = w.console.error;
  w.console.error = function () {
    state.consoleErrors.push({ t: Date.now(), args: Array.from(arguments).map((a) => {
      try { return String(a); } catch (_) { return '[unstringifiable]'; }
    })});
    return origErr.apply(this, arguments);
  };

  // 2. page errors / unhandled rejections
  w.addEventListener('error', (e) => {
    state.pageErrors.push({
      t: Date.now(), msg: e.message, src: e.filename, line: e.lineno, col: e.colno,
      stack: (e.error && e.error.stack) || null,
    });
  });
  w.addEventListener('unhandledrejection', (e) => {
    state.rejections.push({
      t: Date.now(), reason: String((e.reason && e.reason.message) || e.reason),
      stack: (e.reason && e.reason.stack) || null,
    });
  });

  // 3. fetch() wrap
  const origFetch = w.fetch;
  w.fetch = function (input, init) {
    const url = typeof input === 'string' ? input : ((input && input.url) || String(input));
    const method = ((init && init.method) || (input && input.method) || 'GET').toUpperCase();
    const entry = { t: Date.now(), method, url };
    state.fetches.push(entry);
    return origFetch.apply(this, arguments).then(
      (r) => { entry.status = r.status; return r; },
      (err) => { entry.error = String((err && err.message) || err); throw err; }
    );
  };

  // 4. Worker() wrap (only same-origin URLs)
  const OrigWorker = w.Worker;
  w.Worker = function (url, opts) {
    const w0 = new OrigWorker(url, opts);
    const e = { t: Date.now(), url: String(url) };
    state.workers.push(e);
    w0.addEventListener('error', (ev) => {
      e.error = String((ev && ev.message) || ev);
      e.stack = (ev && ev.error && ev.error.stack) || null;
    });
    w0.addEventListener('messageerror', (ev) => {
      e.messageError = String(ev);
    });
    return w0;
  };

  // 5. serviceWorker state
  if (w.navigator && w.navigator.serviceWorker) {
    w.navigator.serviceWorker.getRegistration().then((r) => {
      if (r) state.swReg = {
        scope: r.scope,
        active: !!(r.active && r.active.scriptURL),
        installing: !!(r.installing && r.installing.scriptURL),
        waiting: !!(r.waiting && r.waiting.scriptURL),
        activeUrl: r.active && r.active.scriptURL,
      };
    }).catch(() => {});
  }

  console.log('[diag] installed — reload the page, then call diag.dump()');
}

w.diag = { install, dump: snapshot };
console.log('[diag] loaded — call diag.install() then reload');
