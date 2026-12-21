// SPDX-License-Identifier: GPL-3.0-or-later
// --pre-js helper: expose IDBFS persistence on the module object.
// Code is injected inside the emscripten factory scope, so FS and IDBFS are
// in scope. Requires -lidbfs.js at link time.

Module.csolvePersistMount = function (dir) {
  return new Promise(function (resolve, reject) {
    try {
      try { FS.mkdir(dir); } catch (e) { /* exists */ }
      FS.mount(IDBFS, {}, dir);
      FS.syncfs(true, function (err) { err ? reject(err) : resolve(); });
    } catch (e) { reject(e); }
  });
};

Module.csolvePersistSync = function () {
  return new Promise(function (resolve, reject) {
    FS.syncfs(false, function (err) { err ? reject(err) : resolve(); });
  });
};

// Reads path; if missing, writes `value` and syncs. Returns {existed, value}.
Module.csolvePersistProbe = async function (path, value) {
  var existing = null;
  try { existing = FS.readFile(path, { encoding: 'utf8' }); } catch (e) { existing = null; }
  if (existing === null) {
    FS.writeFile(path, value);
    await Module.csolvePersistSync();
    return { existed: false, value: value };
  }
  return { existed: true, value: existing };
};
