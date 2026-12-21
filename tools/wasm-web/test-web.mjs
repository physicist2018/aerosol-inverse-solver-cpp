// SPDX-License-Identifier: GPL-3.0-or-later
// End-to-end browser test of the staged WASM page (build-wasm-web/webui/www,
// target csolve-wasm-web): the Vue UI loads state through the wasm worker,
// runs the demo inversion, shows the plot and moments, downloads exports and
// keeps its state across a reload (IDBFS).
//
// Usage: node test-web.mjs
// Env:   CSOLVE_WASM_WWW=DIR (default ../../build-wasm-web/webui/www)
//        PLAYWRIGHT_CHROMIUM_EXECUTABLE=/path/to/chrome (optional)
import { chromium } from 'playwright';
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const www = process.env.CSOLVE_WASM_WWW ||
  path.resolve(here, '../../build-wasm-web/webui/www');
const port = Number(process.env.CSOLVE_TEST_PORT || 8125);

const types = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.wasm': 'application/wasm',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
};

const srv = http.createServer((req, res) => {
  const urlPath = decodeURIComponent(req.url.split('?')[0]);
  const rel = urlPath === '/' ? 'index.html' : urlPath.replace(/^\/+/, '');
  const file = path.join(www, rel);
  if (!file.startsWith(www)) { res.writeHead(403); res.end(); return; }
  fs.readFile(file, (err, data) => {
    if (err) { res.writeHead(404); res.end('not found'); return; }
    res.writeHead(200, {
      'Content-Type': types[path.extname(file)] || 'application/octet-stream',
      'Cross-Origin-Opener-Policy': 'same-origin',
      'Cross-Origin-Embedder-Policy': 'require-corp',
      'Cross-Origin-Resource-Policy': 'same-origin',
    });
    res.end(data);
  });
});
await new Promise((r) => srv.listen(port, '127.0.0.1', r));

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
  const ctx = await browser.newContext({ acceptDownloads: true });
  const page = await ctx.newPage();
  const consoleErrors = [];
  page.on('console', (msg) => {
    if (msg.type() === 'error') consoleErrors.push(msg.text());
  });
  page.on('pageerror', (e) => consoleErrors.push('pageerror: ' + e.message));

  await page.goto('http://127.0.0.1:' + port + '/index.html');
  check('crossOriginIsolated', await page.evaluate(() => window.crossOriginIsolated));
  check('wasm flag', await page.evaluate(() => window.__CSOLVE_WASM === true));

  // App mounted and state loaded through the bridge.
  await page.waitForFunction(() => {
    const el = document.querySelector('#status');
    return el && el.textContent.trim().length > 0;
  }, null, { timeout: 60000 });
  const st0 = await page.textContent('#status');
  check('status loaded', st0.trim() === 'Готово', JSON.stringify(st0.trim()));

  // Run the default demo.
  await page.getByRole('button', { name: 'Запустить расчёт' }).click();
  await page.waitForFunction(() => {
    const el = document.querySelector('#status');
    return el && el.textContent.includes('Расчёт завершён');
  }, null, { timeout: 180000 });
  check('run finished', true, JSON.stringify((await page.textContent('#status')).trim()));

  // Distribution plot rendered.
  await page.waitForSelector('.js-plotly-plot', { timeout: 30000 });
  check('distribution plot', (await page.locator('.js-plotly-plot').count()) > 0);

  // Moments tab shows retrieved values (the default demo: r_eff ~ 0.1964).
  await page.getByRole('button', { name: 'Моменты', exact: true }).click();
  await page.waitForFunction(() => {
    const t = document.body.textContent || '';
    return t.includes('Эффективный радиус') && !t.includes('Нет данных. Выполните расчёт');
  }, null, { timeout: 30000 });
  const momentsText = await page.locator('.tab-body').textContent();
  const m = momentsText.match(/Эффективный радиус[^\d]*([0-9.]+)/);
  check('moments r_eff', !!m, m ? 'r_eff=' + m[1] : momentsText.slice(0, 200));

  // Dismiss the "Сохранено" alert after an export.
  const dismissDialogs = async () => {
    await page.waitForTimeout(300);
    while ((await page.locator('.dialog button', { hasText: 'ОК' }).count()) > 0) {
      await page.locator('.dialog button', { hasText: 'ОК' }).first().click();
      await page.waitForTimeout(200);
    }
  };

  // Back to the distribution tab and export JSON (dialog path -> download).
  await page.getByRole('button', { name: 'Распределение', exact: true }).click();
  const dlPromise = page.waitForEvent('download', { timeout: 30000 });
  await page.getByRole('button', { name: 'Экспорт JSON…' }).click();
  await page.locator('.dialog button', { hasText: 'ОК' }).click();
  const dl = await dlPromise;
  check('export json download', dl.suggestedFilename() === 'result.json',
        'file=' + dl.suggestedFilename());
  const dlPath = await dl.path();
  const dlSize = dlPath && fs.existsSync(dlPath) ? fs.statSync(dlPath).size : 0;
  check('export json content', dlSize > 1000, 'bytes=' + dlSize);
  await dismissDialogs();

  // Export SVG: the endpoint writes the main plot plus the spectrum panels;
  // every file must arrive as a download.
  const svgNames = [];
  const onDl = (d) => svgNames.push(d.suggestedFilename());
  page.on('download', onDl);
  await page.getByRole('button', { name: 'Экспорт SVG…' }).click();
  await page.locator('.dialog button', { hasText: 'ОК' }).click();
  await page.waitForTimeout(2500);
  page.off('download', onDl);
  check('export svg download', svgNames.includes('result.svg'), 'files=' + svgNames.join(','));
  await dismissDialogs();

  // Export report (.docx).
  const repPromise = page.waitForEvent('download', { timeout: 30000 });
  await page.getByRole('button', { name: 'Отчёт .docx/.odt…' }).click();
  await page.locator('.dialog button', { hasText: 'ОК' }).click();
  const rep = await repPromise;
  const repPath = await rep.path();
  const repSize = repPath && fs.existsSync(repPath) ? fs.statSync(repPath).size : 0;
  check('export report download', rep.suggestedFilename() === 'report.docx' && repSize > 1000,
        'file=' + rep.suggestedFilename() + ' bytes=' + repSize);
  await dismissDialogs();

  // Persistence: change an argument in the UI, reload, value must survive
  // (Session writes web-state.json on POST; the worker syncs IDBFS).
  const waitFormState = async () => {
    await page.waitForFunction(() => {
      const row = [...document.querySelectorAll('.row')].find(
        (r) => ((r.querySelector('label') || {}).textContent || '').trim() === 'Моды');
      const sel = row && row.querySelector('select');
      return sel && sel.value !== '';
    }, null, { timeout: 60000 });
  };
  const modesValue = () =>
    page
      .locator('.row')
      .filter({ has: page.locator('label', { hasText: 'Моды' }) })
      .locator('select')
      .inputValue();
  await waitFormState();
  await page
    .locator('.row')
    .filter({ has: page.locator('label', { hasText: 'Моды' }) })
    .locator('select')
    .selectOption('fit');
  await page.waitForTimeout(1000);
  check('modes set', (await modesValue()) === 'fit', 'modes=' + (await modesValue()));
  await page.reload();
  await waitFormState();
  const modesAfter = await modesValue();
  check('state persisted across reload', modesAfter === 'fit', 'modes=' + modesAfter);

  // C++ stderr goes to console.error via Emscripten printErr; the table
  // warning is expected (same as the native CLI).
  const realErrors = consoleErrors.filter((t) => !t.startsWith('[warning]'));
  check('no console errors', realErrors.length === 0,
        realErrors.slice(0, 3).join(' | '));
} catch (e) {
  check('test crashed', false, String((e && e.message) || e));
} finally {
  await browser.close();
  srv.close();
}
console.log(failures === 0 ? 'WEB: PASS' : 'WEB: FAIL (' + failures + ')');
process.exit(failures === 0 ? 0 : 1);
