// SPDX-License-Identifier: GPL-3.0-or-later
// IDBFS persistence check: two launches of a persistent browser profile.
// Run 1 writes a file into the IDBFS mount and syncs; run 2 must read it back.
//
// Usage: node test-persist.mjs
// Set PLAYWRIGHT_CHROMIUM_EXECUTABLE to use a specific Chromium binary.
import { chromium } from 'playwright';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const port = 8123;
const profile = path.join(here, '.persist-profile');
fs.rmSync(profile, { recursive: true, force: true });

const srv = spawn(process.execPath, [path.join(here, 'serve.mjs'), String(port)], {
  stdio: ['ignore', 'pipe', 'pipe'],
});
srv.stdout.on('data', (d) => process.stdout.write('[srv] ' + d));
await new Promise((r) => setTimeout(r, 500));

const exe = process.env.PLAYWRIGHT_CHROMIUM_EXECUTABLE;
const launchOpts = { headless: true, ...(exe ? { executablePath: exe } : {}) };

async function runOnce(label) {
  const ctx = await chromium.launchPersistentContext(profile, launchOpts);
  try {
    const page = ctx.pages()[0] || (await ctx.newPage());
    page.on('pageerror', (e) => console.log('[pageerror]', e.message));
    await page.goto('http://127.0.0.1:' + port + '/index.html?test=persist');
    await page.waitForFunction(() => window.__result || window.__error, null, { timeout: 60000 });
    const out = await page.evaluate(() => ({ result: window.__result, error: window.__error }));
    console.log(label + ':', JSON.stringify(out));
    return out;
  } finally {
    await ctx.close();
  }
}

let failed = false;
try {
  const first = await runOnce('run 1');
  const second = await runOnce('run 2');
  const r1 = first.result && first.result.result;
  const r2 = second.result && second.result.result;
  failed = !(r1 && r2 && r1.existed === false && r2.existed === true && r2.value === r1.value);
  console.log(failed ? 'PERSIST: FAIL' : 'PERSIST: PASS');
} finally {
  srv.kill();
  fs.rmSync(profile, { recursive: true, force: true });
}
process.exit(failed ? 1 : 0);
