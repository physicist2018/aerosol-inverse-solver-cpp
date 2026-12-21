// SPDX-License-Identifier: GPL-3.0-or-later
// Sanity check of the native csolve-web UI after the WASM hook was added to
// api.js: the page must load state through the regular fetch() path.
//
// Usage: node test-native-web.mjs
// Env:   CSOLVE_WEB_BIN=/path/to/aerosol-inverse-solver-cpp-web
//        PLAYWRIGHT_CHROMIUM_EXECUTABLE=/path/to/chrome (optional)
import { chromium } from 'playwright';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const bin = process.env.CSOLVE_WEB_BIN ||
  path.resolve(here, '../../build/webui/aerosol-inverse-solver-cpp-web');
const port = Number(process.env.CSOLVE_TEST_PORT || 8795);

const srv = spawn(bin, ['--port', String(port)], { stdio: ['ignore', 'pipe', 'pipe'] });
srv.stdout.on('data', (d) => process.stdout.write('[srv] ' + d));
srv.stderr.on('data', (d) => process.stdout.write('[srv] ' + d));
await new Promise((r) => setTimeout(r, 700));

const exe = process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE;
const browser = await chromium.launch({
  headless: true,
  ...(exe ? { executablePath: exe } : {}),
});
let failures = 0;
function check(name, cond, extra) {
  console.log((cond ? 'ok   ' : 'FAIL ') + name + (extra ? '  ' + extra : ''));
  if (!cond) failures++;
}
try {
  const page = await browser.newPage();
  const errs = [];
  page.on('pageerror', (e) => errs.push('pageerror: ' + e.message));
  await page.goto('http://127.0.0.1:' + port + '/index.html');
  check('wasm flag off', await page.evaluate(() => window.__CSOLVE_WASM === undefined));
  await page.waitForFunction(() => {
    const el = document.querySelector('#status');
    return el && el.textContent.trim().length > 0;
  }, null, { timeout: 30000 });
  const st = await page.textContent('#status');
  check('state loaded via fetch', st.trim() === 'Готово', JSON.stringify(st.trim()));
  check('no page errors', errs.length === 0, errs.slice(0, 2).join(' | '));
} catch (e) {
  check('test crashed', false, String((e && e.message) || e));
} finally {
  await browser.close();
  srv.kill();
}
console.log(failures === 0 ? 'NATIVE WEB: PASS' : 'NATIVE WEB: FAIL (' + failures + ')');
process.exit(failures === 0 ? 0 : 1);
