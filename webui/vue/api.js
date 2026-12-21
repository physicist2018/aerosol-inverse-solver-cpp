// SPDX-License-Identifier: GPL-3.0-or-later
// Thin wrappers around the csolve-web JSON API.

import { store } from './store.js';

// Browser-only (WASM) build: the same JSON API is served by a Web Worker
// (wasm-bridge.js) instead of an HTTP server; window.__CSOLVE_WASM is set by
// the WASM page (webui/wasm/index.html).
let wasmBridge = null;
function wasm() {
  if (typeof window === 'undefined' || !window.__CSOLVE_WASM) return null;
  if (!wasmBridge) {
    wasmBridge = import('./wasm-bridge.js').catch((e) => {
      console.error('csolve wasm bridge failed to load:', e);
      return null;
    });
  }
  return wasmBridge;
}

async function api(path, opt) {
  const w = await wasm();
  if (w) return w.wasmApi(path, opt);
  const r = await fetch(path, opt);
  const txt = await r.text();
  let j = null;
  try { j = JSON.parse(txt); } catch (e) { /* not JSON */ }
  if (!r.ok) throw new Error((j && j.error) || txt || r.statusText);
  return j;
}

export const get = (p) => api(p);
export const postJ = (p, body) => api(p, {
  method: 'POST', headers: { 'Content-Type': 'application/json' },
  body: JSON.stringify(body || {}),
});
export const postT = (p, text) => api(p, {
  method: 'POST', headers: { 'Content-Type': 'text/plain' }, body: text,
});

export async function loadState() {
  store.state = await get('/api/state');
}

export function patchArgs(args) { return postJ('/api/args', args); }
export function patchFlags(flags) { return postJ('/api/flags', flags); }
export async function loadMeasurement(path) {
  store.state = await postJ('/api/load/measurement', { path });
}
export async function loadBatch(path) {
  store.state = await postJ('/api/load/batch', { path });
}

export async function pollStatus() {
  const wasRunning = store.status.running;
  const s = await get('/api/status');
  store.status = s;
  if (wasRunning && !s.running) store.refreshKey++;
}

export async function pollLog() {
  const l = await get('/api/log?since=' + store.logSeq);
  store.logSeq = l.seq;
  if (l.lines.length) {
    for (const x of l.lines) store.log.push(x);
    if (store.log.length > 5000) store.log.splice(0, store.log.length - 5000);
  }
}

export async function startRun(batch) {
  await postJ('/api/run?mode=' + (batch ? 'batch' : 'single'), {});
  await pollStatus();
}

export async function cancelRun() { await postJ('/api/cancel', {}); }

export async function clearLog() {
  await postJ('/api/log/clear', {});
  store.log = [];
}

export function getDistribution(o) {
  return get(`/api/result/distribution?logY=${o.logY}&showBest=${o.showBest}&maxBest=${o.maxBest}`);
}

export function getCoefficients(logY) {
  return get(`/api/result/coefficients?logY=${logY}`);
}
export function getMoments() { return get('/api/result/moments'); }
export function getDepol() { return get('/api/result/depol'); }
export function getSpectra() { return get('/api/result/spectra'); }
export function getEnsemble() { return get('/api/result/ensemble'); }
export function getEnsembleCurve(i) { return get('/api/result/ensemble/curve?i=' + i); }
export function getDiagnosticsModels() { return get('/api/result/diagnostics/models'); }
export function getDiagnostics(m, cond) {
  return get(`/api/result/diagnostics?m=${m}&cond=${cond}`);
}
export function getBatchTable() { return get('/api/batch/table'); }
export function getBatchAltitude(i, o) {
  return get(`/api/batch/altitude?i=${i}&logY=${o.logY}&coefLogY=${o.coefLogY}&showBest=${o.showBest}&maxBest=${o.maxBest}`);
}
export function getBatchSummary() { return get('/api/batch/summary'); }
export function exportFile(endpoint, path) { return postJ(endpoint, { path }); }

export function setMeasurement(m) { return postJ('/api/measurement', m); }
export function parseMeasurementText(text) { return postT('/api/measurement/parse', text); }
export function getMeasurementJsonText() { return get('/api/measurement/json'); }
export async function saveMeasurementPath(path) {
  store.state = await postJ('/api/save/measurement', { path });
}

export function setBatch(b) { return postJ('/api/batch', b); }
export function parseBatchText(text) { return postT('/api/batch/parse', text); }
export function getBatchText() { return get('/api/batch/text'); }
export async function saveBatchPath(path) {
  store.state = await postJ('/api/save/batch', { path });
}

export function getAbout() { return get('/api/about'); }
