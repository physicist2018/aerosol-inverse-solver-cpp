# WASM-мост `csolve-wasm`: этапы 1–2

Браузерный слой (`webui/`) разделён на две части: транспортно-нейтральное
ядро и транспорт. HTTP-сервер (`server.cpp`, cpp-httplib) и WASM-мост
(`wasm_api.cpp`, Embind) — два адаптера над одним и тем же API
(`api_dispatch.cpp`), поэтому браузерный билд отвечает теми же JSON'ами,
что и `csolve-web`.

## Архитектура

| Компонент | Роль |
| --- | --- |
| `webui/api_dispatch.{hpp,cpp}` | Все 37 роутов `/api/*`: `dispatchApi(Session&, ApiRequest, ApiResponse)` — те же пути, коды (200/400/404/409), тексты ошибок, разбор query и `path` из body |
| `webui/server.cpp` | Адаптер httplib: один обработчик `GET/POST /api/.*` → `dispatchApi` |
| `webui/wasm_api.cpp` | Адаптер Embind: `call(method, path, query, body) → {status, contentType, body}`, `setConfigDir(dir)` |
| `webui/wasm/persist.js` | `--pre-js`: `csolvePersistMount(dir)`, `csolvePersistSync()`, `csolveReadFile(path)` (IDBFS + MEMFS) |
| `webui/session.*` | `Session::saveStateNow()` — явная запись `web-state.json` (в браузере нет штатного завершения процесса) |

Сборка: `-DCSOLVE_BUILD_WASM=ON` (только под Emscripten, иначе ошибка
конфигурации). В `webui/CMakeLists.txt` ядро `csolve_webui_core`
(session/view_model/state_json/api_dispatch) общее; HTTPS-часть
(`csolve_webui_lib`) — только для нативных целей.

### JS-контракт

```js
const m = await createCsolve();            // фабрика (MODULARIZE)
m.setConfigDir('/persist/csolve-gui');     // до первого вызова: куда писать web-state.json
const r = m.call('GET', '/api/state', '', '');          // → {status, contentType, body}
const j = JSON.parse(r.body);
```

Эндпоинты — те же, что у `csolve-web` (`/api/state`, `/api/args`,
`/api/measurement/parse`, `/api/batch/parse`, `/api/run`, `/api/status`,
`/api/log`, `/api/result/*`, `/api/batch/*`, `/api/export/*`, `/api/about`,
`/api/healthz`).

### Персистенция

1. JS монтирует IDBFS в `/persist` и делает `syncfs(true)` (`csolvePersistMount`).
2. `setConfigDir('/persist/csolve-gui')` → `setenv("CSOLVE_GUI_CONFIG", …)` —
   `gui::configDir()` уже читает этот env (правок в `settings.cpp` не нужно).
3. `Session` создаётся лениво при первом API-вызове → после монтирования,
   поэтому `loadState()` видит сохранённый `web-state.json`.
4. После каждого `POST` мост вызывает `Session::saveStateNow()`; JS-обёртка
   после `POST` вызывает `csolvePersistSync()` (syncfs в IndexedDB).

Проверено: `POST /api/args {"nrOut":17,"nr0":3}` → перезапуск браузера с тем
же профилем → `/api/state` возвращает `nrOut=17, nr0=3`
(`BRIDGE PERSIST: PASS`).

## Сборка и проверка

```sh
source <emsdk>/emsdk_env.sh
emcmake cmake -S . -B build-wasm-web -DCMAKE_BUILD_TYPE=Release \
  -DCSOLVE_BUILD_TESTS=OFF -DCSOLVE_BUILD_GUI=OFF \
  -DCSOLVE_BUILD_WEBUI=OFF -DCSOLVE_BUILD_WEBVIEW=OFF \
  -DCSOLVE_BUILD_WASM=ON -DCSOLVE_EMBED_BASES=ON \
  -DCSOLVE_FETCH_EIGEN=ON -DFETCHCONTENT_SOURCE_DIR_EIGEN=<...>/eigen-src
cmake --build build-wasm-web --target csolve-wasm -j 8
# → build-wasm-web/webui/csolve-wasm.js + csolve-wasm.wasm (2.5 МБ)
```

Флаги линковки `csolve-wasm` (в `webui/CMakeLists.txt`): `--bind`,
`-lidbfs.js`, `--pre-js webui/wasm/persist.js`, `-sMODULARIZE=1`,
`-sEXPORT_NAME=createCsolve`, `-sALLOW_MEMORY_GROWTH=1`,
`-sINITIAL_MEMORY=64MB`, `-sSTACK_SIZE=8MB`, `-sMAXIMUM_MEMORY=2GB`,
`-sPTHREAD_POOL_SIZE=8`, `-sPTHREAD_POOL_SIZE_STRICT=0`,
`-sINCOMING_MODULE_JS_API=…,noExitRuntime`. Компиляция всех целей стенда:
`-pthread -fexceptions` (см. `docs/wasm-spike.md` о причинах).

Проверка (node и headless Chromium, harness в `build/wasm-spike/`):
`/api/healthz`, `/api/state`, невалидный `/api/args` → 400, `/api/run` →
поллинг `/api/status` → `/api/result/moments`; полный демо-прогон через мост
даёт ровно нативные числа (`reff 0.19641974`, `volConc 62.835229`,
`N 6473.2057`, `mRe 1.54`, `mIm 0.004744`). Нативные `csolve_tests` —
111/111, селфтесты `csolve-web`/`csolve-webview` — `ok`.

## Найденные грабли (дополнение к `docs/wasm-spike.md`)

| Симптом | Причина | Решение |
| --- | --- | --- |
| После первого же обращения потока к main-потоку (mailbox `checkMailbox`) всё замирает: `pollLoop` не тикает, Job-поток не стартует | В `INCOMING_MODULE_JS_API` не было `noExitRuntime` → символ `$noExitRuntime` не попадал в сборку, а при `PTHREADS` Emscripten выбирает `keepRuntimeAlive() = runtimeKeepaliveCounter > 0` (всегда 0) → `maybeExit` в `callUserCallback` вызывает `_exit()` → `_proc_exit` → `terminateAllThreads` | Добавить `noExitRuntime` в `-sINCOMING_MODULE_JS_API` (по умолчанию он `!EXIT_RUNTIME` = true; потоки при этом корректно завершаются — `invokeEntryPoint` сбрасывает его для pthread) |
| `csolve_embed_gen` под node не видит файлы репозитория | MEMFS | `-sNODERAWFS=1` для `csolve_embed_gen` при `EMSCRIPTEN` (утилита штатно работает под node в процессе сборки) |
| `INITIAL_MEMORY=64MB` + `ALLOW_MEMORY_GROWTH=1` — ок | 32 МБ стека Job-потока + 8 МБ поллера выделяются из кучи с ростом памяти; после фикса `noExitRuntime` растёт корректно | — |

## Что дальше (этап 3)

Обвязка страницы: фронтенд `webui/vue/*` как статика, `fetch`-шим в
`api.js` (одна функция `api()` → RPC в Worker → `m.call`), Worker с
`mainScriptUrlOrBlob` + `csolvePersistMount('/persist')` + `setConfigDir`,
`csolvePersistSync()` после `POST`, экспорт: путь в MEMFS →
`csolveReadFile` → `Blob`/download (Vue-компоненты не меняются),
`coi-serviceworker` для COOP/COEP на GitHub Pages.
