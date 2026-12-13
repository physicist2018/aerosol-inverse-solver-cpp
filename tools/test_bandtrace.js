// Quick self-check for the small Plotly helpers duplicated between the Vue
// components. It extracts the real function sources, so the copies cannot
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

// glTraces was removed together with the WebGL renderer: every trace now stays
// on Plotly's SVG engine.

checkBand('webui/vue/components/ResultsTabs.js');
console.log('ok: bandTrace (Vue)');
