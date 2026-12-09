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
      window.Plotly.react(el.value, props.data, layout,
        { responsive: true, displaylogo: false });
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
