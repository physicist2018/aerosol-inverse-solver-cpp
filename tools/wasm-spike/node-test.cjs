// SPDX-License-Identifier: GPL-3.0-or-later
// Node smoke test of the spike wasm module (pthreads work under node too).
const createCsolve = require('./csolve-spike.js');

createCsolve()
  .then((m) => {
    const t0 = Date.now();
    const res = JSON.parse(m.runDemo());
    console.log(JSON.stringify(res), 'wallMs', Date.now() - t0);
  })
  .catch((e) => {
    console.error('ERR', e);
    process.exit(1);
  });
