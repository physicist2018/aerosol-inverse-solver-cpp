# wasm-spike — этап 0: проверка работоспособности `csolve_core` в WASM

Минимальный Embind-мост над `csolve_core`, прогоняющий встроенный демо-расчёт
(тот же, что CLI без аргументов) в node и в браузере. Результаты и выводы —
`docs/wasm-spike.md`; это разведочный эксперимент, не продуктовая сборка.

## Сборка ядра под Emscripten

```sh
source <emsdk>/emsdk_env.sh
emcmake cmake -S . -B build-wasm -DCMAKE_BUILD_TYPE=Release \
  -DCSOLVE_BUILD_TESTS=OFF -DCSOLVE_BUILD_GUI=OFF \
  -DCSOLVE_BUILD_WEBUI=OFF -DCSOLVE_BUILD_WEBVIEW=OFF \
  -DCSOLVE_FETCH_EIGEN=ON -DFETCHCONTENT_SOURCE_DIR_EIGEN=<...>/eigen-src \
  -DCSOLVE_EMBED_BASES=ON \
  -DCMAKE_CXX_FLAGS="-pthread -fexceptions" \
  -DCMAKE_EXE_LINKER_FLAGS="-pthread -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB -sSTACK_SIZE=8MB -sMAXIMUM_MEMORY=2GB"
cmake --build build-wasm --target csolve_core -j 8
```

Примечания:
- `-fexceptions` обязателен: по умолчанию Emscripten 7 компилирует с
  `-fignore-exceptions`, и исключения ядра (разбор входа, ошибки валидации)
  не работают.
- `csolve_embed_gen` — хост-утилита; под node её файловый ввод-вывод не видит
  файлы репозитория (MEMFS). Для эксперимента `build/generated/embedded_bases.cpp`
  из нативной сборки копируется в `build-wasm/generated/` (штатное решение —
  собирать embed-утилиту для хоста отдельно).
- `-pthread` требует `SharedArrayBuffer`, т.е. cross-origin isolation
  (`COOP: same-origin`, `COEP: require-corp`) на странице; `serve.mjs`
  выставляет эти заголовки.
- `-sPTHREAD_POOL_SIZE=N` обязателен для запуска модуля в Web Worker:
  ленивое создание pthread-воркеров из заблокированного `Atomics.wait`
  родительского потока даёт deadlock в Chromium (см. `docs/wasm-spike.md`).

## Сборка моста

```sh
em++ -std=c++23 -O2 -pthread -fexceptions -I src -I <eigen-src> \
  tools/wasm-spike/spike_api.cpp build-wasm/libcsolve_core.a \
  --bind -lidbfs.js --pre-js tools/wasm-spike/idbfs-pre.js \
  -sMODULARIZE=1 -sEXPORT_NAME=createCsolve \
  -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB -sSTACK_SIZE=8MB \
  -sMAXIMUM_MEMORY=2GB -sPTHREAD_POOL_SIZE=8 -sPTHREAD_POOL_SIZE_STRICT=0 \
  -sINCOMING_MODULE_JS_API=ENVIRONMENT,arguments,locateFile,print,printErr,onAbort,onRuntimeInitialized,mainScriptUrlOrBlob,wasmBinary,instantiateWasm,noInitialRun \
  -o tools/wasm-spike/csolve-spike.js
```

`mainScriptUrlOrBlob` в `INCOMING_MODULE_JS_API` нужен, чтобы передать
pthread-воркерам URL скрипта модуля (внутри Web Worker `self.location` — это
скрипт-загрузчик, а не модуль).

## Запуск

```sh
node tools/wasm-spike/node-test.cjs             # node: pthreads работают
cd tools/wasm-spike && npm i && npm run browser-test   # Chromium (headless)
node test-persist.mjs                          # IDBFS: файл переживает перезапуск
# при необходимости: PLAYWRIGHT_CHROMIUM_EXECUTABLE=/path/to/chrome
```

Ожидаемый результат (headless Chromium, 8 «ядер»):

```
crossOriginIsolated: true
spike result: {"result":{"id":2,"ok":true,"result":{"ms":316.05,"jobs":8,
  "rEff":0.19641974,"vol":62.835229,"n":6473.2057,"mRe":1.54,"mIm":0.004744,
  "solutions":2072,"channels":5,"logLines":129},"wallMs":318.7}}
```

`rEff = 0.1964 мкм` совпадает с нативным демо-расчётом (`0.1964 um`).

`idbfs-pre.js` вешает на `Module` асинхронные методы `csolvePersistMount`
(`FS.mount(IDBFS, …)` + `syncfs(true)`) и `csolvePersistProbe`
(чтение/запись + `syncfs(false)`); `?test=persist` в `index.html` гоняет
проверку персиста.
