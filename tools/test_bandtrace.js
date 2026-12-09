// Quick self-check for the small Plotly helpers duplicated in the two web UIs.
// It extracts the real function sources from each file, so the copies cannot
// silently drift apart. Run: node tools/test_bandtrace.js
'use strict';

const fs = require('fs');
const assert = require('assert');

function extract(file, name) {
  const src = fs.readFileSync(file, 'utf8');
  const start = src.indexOf('function ' + name + '(');
  if (start < 0) throw new Error(name + ' not found in ' + file);
  let depth = 0;
  for (let j = src.indexOf('{', start); j < src.length; j++) {
    if (src[j] === '{') depth++;
    else if (src[j] === '}' && --depth === 0) return src.slice(start, j + 1);
  }
  throw new Error('unbalanced braces in ' + file);
}

const FILES = ['webui/static/app.js', 'webui/vue/components/ResultsTabs.js',
  'webui/static/app.js', 'webui/vue/components/PlotlyChart.js'];

// bandTrace: upper edge forward, lower edge back, null-separated runs.
function checkBand(file) {
  const bandTrace = eval('(' + extract(file, 'bandTrace') + ')');

  // Contiguous envelope -> one closed polygon (null terminator appended).
  let t = bandTrace([1, 2, 3], [1, 2, 1], [4, 5, 4], 'red', 'огибающая');
  assert.deepStrictEqual(t.x, [1, 2, 3, 3, 2, 1, null]);
  assert.deepStrictEqual(t.y, [4, 5, 4, 1, 2, 1, null]);
  assert.strictEqual(t.fill, 'toself');
  assert.strictEqual(t.fillcolor, 'red');
  assert.strictEqual(t.name, 'огибающая');

  // Gap in x -> two separate polygons.
  t = bandTrace([1, 2, null, 4, 5], [0, 0, null, 0, 0], [2, 2, null, 3, 3], 'red', 'b');
  assert.deepStrictEqual(t.x, [1, 2, 2, 1, null, 4, 5, 5, 4, null]);
  assert.deepStrictEqual(t.y, [2, 2, 0, 0, null, 3, 3, 0, 0, null]);

  // Masked point (JSON null) splits runs; single-point runs are dropped.
  t = bandTrace([1, 2, 3, 4], [0, null, 2, 3], [1, 1, 3, 4], 'red', 'b');
  assert.deepStrictEqual(t.x, [3, 4, 4, 3, null]);
  assert.deepStrictEqual(t.y, [3, 4, 3, 2, null]);

  // Non-finite values are treated as gaps.
  t = bandTrace([1, 2], [0, NaN], [1, 1], 'red', 'b');
  assert.deepStrictEqual(t.x, []);
  assert.deepStrictEqual(t.y, []);
}

// glTraces: scatter -> scattergl only for numeric, non-category coordinates.
function checkGl(file) {
  const numericCoords = eval('(' + extract(file, 'numericCoords') + ')');
  const webglAvailable = () => true; // eslint-disable-line no-unused-vars
  const glTraces = eval('(' + extract(file, 'glTraces') + ')');

  const pts = (x) => [{ x, y: [1, 2], mode: 'lines' }];

  assert.strictEqual(glTraces(pts([1, 2]))[0].type, 'scattergl');
  // Category axis (channel names) must stay on SVG.
  assert.strictEqual(glTraces(pts(['a', 'b']))[0].type, undefined);
  // Missing coordinates stay on SVG.
  assert.strictEqual(glTraces([{ y: [1, 2] }])[0].type, undefined);
  // Non-scatter traces are left alone.
  const hm = [{ type: 'heatmap', x: [1, 2], y: [1, 2], z: [[1, 2]] }];
  assert.strictEqual(glTraces(hm)[0].type, 'heatmap');
  // The input trace object is not mutated.
  const orig = pts([1, 2]);
  glTraces(orig);
  assert.strictEqual(orig[0].type, undefined);
}

checkBand(FILES[0]);
checkBand(FILES[1]);
checkGl(FILES[2]);
checkGl(FILES[3]);
console.log('ok: bandTrace (2 files), glTraces (2 files)');
