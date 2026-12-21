// SPDX-License-Identifier: GPL-3.0-or-later
// --pre-js helpers for the WASM bridge. The code is injected into the
// emscripten factory scope, so FS and IDBFS are in scope (-lidbfs.js).

// Mounts IndexedDB-backed persistence at `dir` and loads the saved tree.
Module.csolvePersistMount = function (dir) {
  return new Promise(function (resolve, reject) {
    try {
      try { FS.mkdir(dir); } catch (e) { /* already exists */ }
      FS.mount(IDBFS, {}, dir);
      FS.syncfs(true, function (err) { err ? reject(err) : resolve(); });
    } catch (e) { reject(e); }
  });
};

// Flushes the in-memory filesystem tree to IndexedDB.
Module.csolvePersistSync = function () {
  return new Promise(function (resolve, reject) {
    FS.syncfs(false, function (err) { err ? reject(err) : resolve(); });
  });
};

// Reads a file from the virtual filesystem (used to download exports that the
// dispatcher wrote into MEMFS). Returns a Uint8Array or null.
Module.csolveReadFile = function (path) {
  try {
    return FS.readFile(path);
  } catch (e) {
    return null;
  }
};
