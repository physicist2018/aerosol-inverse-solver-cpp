// SPDX-License-Identifier: GPL-3.0-or-later
// Spike browser test: serve with COOP/COEP, load the page, wait for the demo
// run result from the wasm worker and print it.
//
// Usage: node test-browser.mjs [jobs=N]
// Set PLAYWRIGHT_CHROMIUM_EXECUTABLE to use a specific Chromium binary.
import { chromium } from 'playwright';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const port = 8123;

const srv = spawn(process.execPath, [path.join(here, 'serve.mjs'), String(port)], {
  stdio: ['ignore', 'pipe', 'pipe'],
});
srv.stdout.on('data', (d) => process.stdout.write('[srv] ' + d));
srv.stderr.on('data', (d) => process.stderr.write('[srv-err] ' + d));
await new Promise((r) => setTimeout(r, 500));

const exe = process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE;
const browser = await chromium.launch({
  headless: true,
  ...(exe ? { executablePath: exe } : {}),
});
let failed = false;
try {
  const page = await browser.newPage();
  page.on('console', (msg) => console.log('[page]', msg.type(), msg.text()));
  page.on('pageerror', (e) => console.log('[pageerror]', e.message));
  const query = process.argv[2] ? '?' + process.argv[2] : '';
  await page.goto('http://127.0.0.1:' + port + '/index.html' + query);
  const coi = await page.evaluate(() => window.crossOriginIsolated);
  console.log('crossOriginIsolated:', coi);
  await page.waitForFunction(() => window.__result || window.__error, null, { timeout: 60000 });
  const out = await page.evaluate(() => ({ result: window.__result, error: window.__error }));
  console.log('spike result:', JSON.stringify(out));
  failed = !out.result || !out.result.ok;
} finally {
  await browser.close();
  srv.kill();
}
process.exit(failed ? 1 : 0);
