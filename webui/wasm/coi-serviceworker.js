// SPDX-License-Identifier: GPL-3.0-or-later
// Service worker that adds COOP/COEP headers to every same-origin response, so
// SharedArrayBuffer (and therefore the pthread pool in csolve-wasm) works on
// static hosts such as GitHub Pages that cannot set response headers.

self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', (event) => event.waitUntil(self.clients.claim()));

self.addEventListener('fetch', (event) => {
  const req = event.request;
  if (req.cache === 'only-if-cached' && req.mode !== 'same-origin') return;
  event.respondWith(
    fetch(req)
      .then((resp) => {
        if (resp.status === 0) return resp;
        const headers = new Headers(resp.headers);
        headers.set('Cross-Origin-Opener-Policy', 'same-origin');
        headers.set('Cross-Origin-Embedder-Policy', 'require-corp');
        headers.set('Cross-Origin-Resource-Policy', 'cross-origin');
        return new Response(resp.body, {
          status: resp.status,
          statusText: resp.statusText,
          headers,
        });
      })
  );
  // Network errors propagate to the browser as-is (net::ERR_*). Previously
  // we returned `new Response(String(err), { status: 502 })`, but Chromium
  // forks (Yandex Browser, Chrome, Edge) then log "502 Bad Gateway" for
  // every transient CDN failure or in-flight request the worker happened to
  // intercept via clients.claim() — masking the real cause and confusing
  // users. Letting the browser handle the error shows the genuine reason
  // (net::ERR_FAILED, net::ERR_ABORTED, etc.) and recovers on the next load.
});
