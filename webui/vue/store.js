// SPDX-License-Identifier: GPL-3.0-or-later
// Shared reactive state for the Vue client. One store, updated by polling.

import { reactive } from './vue.esm-browser.prod.js';

export const store = reactive({
  // Full /api/state snapshot.
  state: {
    args: {},
    measurement: { channels: [], depolarization: [] },
    batch: { channels: [], alt: [], data: [], depWl: [], dep: [] },
    demo: true,
    batchMode: false,
    batchReport: false,
    batchReportOdt: false,
    jsonPath: '',
    batchPath: '',
  },
  // /api/status snapshot.
  status: {
    running: false, stage: '', fraction: -1, message: '',
    status: 'Готово', error: '', memory: 0, threads: 0, activeWorkers: 0, hasSingle: false, hasBatch: false,
  },
  log: [],
  logSeq: 0,
  logAutoScroll: true,
  // Incremented when a run finishes, so result tabs reload.
  refreshKey: 0,
  // Incremented when a run starts, so result tabs clear the old data.
  runStartKey: 0,
  currentTab: 'dist',
});
