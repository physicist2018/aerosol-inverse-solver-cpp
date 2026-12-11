// SPDX-License-Identifier: GPL-3.0-or-later
// Thin declarative wrapper around Plotly. All imperative Plotly calls live here.

import { defineComponent, ref, onMounted, onBeforeUnmount, watch } from '../vue.esm-browser.prod.js';

function baseLayout() {
  return {
    paper_bgcolor: '#232327', plot_bgcolor: '#232327',
    font: { color: '#ccc', size: 11 },
    margin: { l: 62, r: 18, t: 30, b: 52 },
    legend: { orientation: 'h', y: -0.2 },
    xaxis: { gridcolor: '#333', zerolinecolor: '#333' },
    yaxis: { gridcolor: '#333', zerolinecolor: '#333' },
  };
}

// Plotly renders 2-D Cartesian traces to SVG unless the trace type ends in
// "gl". Converting plain scatter traces to scattergl puts them on the GPU
// (WebGL), which keeps zoom/pan smooth on dense series. `heatmap` stays SVG on
// purpose: `heatmapgl` is deprecated in Plotly 2.x (removal planned) and the
// diagnostics grid is small enough that SVG is not a bottleneck.
let WEBGL_OK = null;
function webglAvailable() {
  if (WEBGL_OK !== null) return WEBGL_OK;
  try {
    const c = document.createElement('canvas');
    WEBGL_OK = !!(window.WebGLRenderingContext &&
      (c.getContext('webgl') || c.getContext('experimental-webgl')));
  } catch (e) { WEBGL_OK = false; }
  return false;
  //return WEBGL_OK;
}
function glTraces(data) {
  if (!Array.isArray(data) || !webglAvailable()) return data;
  return data.map(tr => {
    if (!tr || (tr.type || 'scatter') !== 'scatter') return tr;
    // scattergl works in numeric coordinates only; the coefficient chart puts
    // channel names on a category axis, so such traces stay on SVG.
    if (!numericCoords(tr.x) || !numericCoords(tr.y)) return tr;
    return Object.assign({}, tr, { type: 'scattergl' });
  });
}
function numericCoords(v) {
  if (!Array.isArray(v)) return false;
  for (let i = 0; i < v.length; i++) if (typeof v[i] === 'string') return false;
  return true;
}
// GL canvases default to 1 device pixel per CSS pixel; match the screen so
// WebGL lines and markers stay sharp on HiDPI displays.
function glPixelRatio() {
  return Math.min(window.devicePixelRatio || 1, 2);
}

export default defineComponent({
  name: 'PlotlyChart',
  props: {
    data: { type: Array, default: () => [] },
    layout: { type: Object, default: () => ({}) },
  },
  setup(props) {
    const el = ref(null);
    function draw() {
      if (!el.value || !window.Plotly) return;
      const layout = Object.assign(baseLayout(), props.layout || {});
      window.Plotly.react(el.value, glTraces(props.data), layout,
        { responsive: true, displaylogo: false, plotGlPixelRatio: glPixelRatio() });
    }
    onMounted(draw);
    watch([() => props.data, () => props.layout], draw, { deep: true });
    onBeforeUnmount(() => {
      if (el.value && window.Plotly) window.Plotly.purge(el.value);
    });
    return { el };
  },
  template: `<div ref="el" class="plotly-host"></div>`,
});
