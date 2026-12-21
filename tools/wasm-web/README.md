# wasm-web — браузерные тесты WASM-страницы

Playwright-тесты для «только браузерной» сборки `csolve-wasm` (этап 3,
`docs/wasm-bridge.md`): статическая страница `csolve-wasm-web`
(`build-wasm-web/webui/www`) с Vue-интерфейсом, подключённым к WASM-модулю
через Web Worker.

## Запуск

Сначала собрать страницу (см. `docs/wasm-bridge.md`):

```sh
source <emsdk>/emsdk_env.sh
emcmake cmake -S . -B build-wasm-web -DCMAKE_BUILD_TYPE=Release \
  -DCSOLVE_BUILD_TESTS=OFF -DCSOLVE_BUILD_GUI=OFF \
  -DCSOLVE_BUILD_WEBUI=OFF -DCSOLVE_BUILD_WEBVIEW=OFF \
  -DCSOLVE_BUILD_WASM=ON -DCSOLVE_EMBED_BASES=ON \
  -DCSOLVE_FETCH_EIGEN=ON -DFETCHCONTENT_SOURCE_DIR_EIGEN=<...>/eigen-src
cmake --build build-wasm-web --target csolve-wasm-web -j 8
# -> build-wasm-web/webui/www/
```

Затем:

```sh
cd tools/wasm-web
npm i
node test-web.mjs          # страница с COOP/COEP, демо-расчёт, экспорт, персист
node test-native-web.mjs   # нативный csolve-web (fetch-путь api.js)
```

Пути/порты переопределяются переменными окружения: `CSOLVE_WASM_WWW`
(каталог страницы), `CSOLVE_WEB_BIN` (нативный бинарник), `CSOLVE_TEST_PORT`,
`PLAYWRIGHT_CHROMIUM_EXECUTABLE` (если браузер Playwright не установлен).

## Что проверяет `test-web.mjs`

1. `crossOriginIsolated` (COOP/COEP) и флаг `window.__CSOLVE_WASM`.
2. Загрузка состояния через мост (`#status` = «Готово»).
3. Демо-расчёт по кнопке «Запустить расчёт» → «Расчёт завершён».
4. График Plotly отрисован; вкладка «Моменты» показывает `r_eff ≈ 0.1964`.
5. Экспорт: JSON (`result.json`), SVG (основной график + спектры: 5 файлов),
   отчёт `.docx` — все файлы приходят скачиванием (MEMFS → Blob).
6. Персистентность: смена параметра в форме → перезагрузка → значение
   сохранилось (IDBFS, `web-state.json`).
7. Отсутствие ошибок в консоли (кроме ожидаемого `[warning] tables …` из
   C++ `stderr`).
