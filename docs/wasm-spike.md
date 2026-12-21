# WASM-этап 0: проверка работоспособности `csolve_core` под Emscripten

Цель этапа — до проектирования браузерного моста проверить на фактах:
собирается ли ядро под WASM, работает ли расчёт, совпадают ли числа с
нативными, каковы размеры/время и как ведут себя потоки и файловая система.
Разведочный стенд — `tools/wasm-spike` (мост `spike_api.cpp` + node/браузер
прогоны), инструменты: Emscripten **7.0.5**, Eigen 3.4 (офлайн-кэш),
node 26, headless Chromium (playwright).

## Итог

`csolve_core` **компилируется и работает под WASM без изменений исходников**;
демо-расчёт в браузере даёт результат, совпадающий с нативным, за **~0.3 с**
с pthread-пулом. Выбранный транспорт A1 (WASM в Web Worker + pthreads)
подтверждён. Обязательные условия — перечислены ниже.

## Сборка

* Те же `CMakeLists.txt`, что и для натива: `emcmake cmake` с
  `CSOLVE_BUILD_TESTS/GUI/WEBUI/WEBVIEW=OFF`, `CSOLVE_EMBED_BASES=ON`;
  `FetchContent` Eigen подменён локальным `FETCHCONTENT_SOURCE_DIR_EIGEN`.
* Флаги: `-pthread` (компиляция и линковка), `-fexceptions`,
  `-sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB -sSTACK_SIZE=8MB
  -sMAXIMUM_MEMORY=2GB`.
* Размеры: CLI-бинарник — `wasm` **2.0 МБ** + 80 КБ JS; Embind-модуль —
  `wasm` **1.63 МБ** + 106 КБ JS (ядро целиком + 684 встроенные таблицы).
* Инициализация модуля в браузере (загрузка wasm + пул 8 pthread-воркеров) —
  **50–70 мс**.

## Результаты (демо-расчёт, `--no-plot`)

| Среда | Время | Числа vs натив | Примечание |
| --- | --- | --- | --- |
| Нативно (8 потоков) | 0.21 с | эталон | `r_eff = 0.1964 мкм` |
| node, CLI-сборка | 0.41 с | байт-в-байт (129 строк) | вывод совпал полностью |
| node, Embind-модуль | 0.49 с | совпадает | `jobs=8`, 2072 решения |
| Chromium, Web Worker, 1 поток | 0.49 с | совпадает | `jobs=1` |
| Chromium, Web Worker, pthreads (8) | 0.32–0.35 с | совпадает | `-sPTHREAD_POOL_SIZE=8` |

Масштабирование по потокам в WASM есть (0.49 → 0.32 с на демо; на batch/
ensemble выигрыш должен быть больше — проверить на этапе 3).

## Найденные ограничения и решения

| Факт (проверен пробой/прогоном) | Следствие |
| --- | --- |
| Emscripten 7 по умолчанию компилирует с **`-fignore-exceptions`** | Обязателен `-fexceptions`: ядро активно бросает/ловит исключения (разбор входа, валидация) |
| Без `-pthread`: `hardware_concurrency() == 1`, `pthread_create` → ошибка (`rc=138`), **`std::thread` → Aborted** | `parallel.hpp` при ошибке `pthread_create` сам откатывается в последовательный режим, но `gui::Job` (`WorkerThread`) и `Session::poller_` (`std::thread`) без `-pthread` падают → для A1 нужен `-pthread` |
| С `-pthread`: `hardware_concurrency()` = 8, потоки работают в node и в браузере | Многопоточность сохраняется |
| **Deadlock в Chromium**: если родительский Worker заблокирован в `Atomics.wait`, вложенный Worker не начинает исполнение скрипта | Ленивое создание pthread-воркеров во время расчёта зависает. Решение — `-sPTHREAD_POOL_SIZE=N` (пул создаётся на этапе асинхронной инициализации модуля, до блокировок) + `-sPTHREAD_POOL_SIZE_STRICT=0` |
| Внутри Web Worker `self.location` — скрипт-загрузчик, а не модуль; `mainScriptUrlOrBlob` не входит в дефолтный `INCOMING_MODULE_JS_API` | Добавить `mainScriptUrlOrBlob` в `-sINCOMING_MODULE_JS_API=...` и передать `new URL('csolve-spike.js', self.location.href).href` в фабрику модуля |
| `std::filesystem` работает (Emscripten 7: `FILESYSTEM=true` по умолчанию, MEMFS) | `tables.cpp`, `plot*.cpp`, `report_doc.cpp`, `session.cpp` компилируются без правок |
| Хост-утилита `csolve_embed_gen` под node не видит файлы репозитория (MEMFS) | Для сборки embed-баз нужна нативная сборка утилиты (или `-sNODERAWFS`); в стенде использован `embedded_bases.cpp` из нативной сборки |
| `-pthread + ALLOW_MEMORY_GROWTH` даёт предупреждение Emscripten | Рассмотреть `-sGROWABLE_ARRAYBUFFERS=2` (позже, оптимизация) |
| COOP/COEP-заголовки → `crossOriginIsolated: true` | Нужны на хостинге; для GitHub Pages — `coi-serviceworker` (этап 3) |

## Стек потоков (`pthread_attr_setstacksize`)

Проверено по исходникам musl/Emscripten и пробой (`build/stack-probe.cpp`):

* `pthread_attr_setstacksize` — musl: проверяется только
  `size - PTHREAD_STACK_MIN > SIZE_MAX/4` → `EINVAL`; **`PTHREAD_STACK_MIN` =
  2048 байт** (не мешает ни 8, ни 32 МБ).
* Размер используется **точно**: `getstacksize` возвращает 8192/32768 КБ;
  поток с рекурсией на 4 МБ (стек 8 МБ) и 20 МБ (стек 32 МБ) отрабатывает
  без падения.
* Стек не виртуальный, а `malloc`-ится из линейной памяти wasm
  (`emscripten_builtin_malloc`) и остаётся занятым на всё время жизни потока.
* `DEFAULT_PTHREAD_STACK_SIZE` по умолчанию = `STACK_SIZE` (64 КБ) — для
  лёгких потоков (`Session::poller_`) достаточно; `gui::Job` (`WorkerThread`)
  и `parallel.hpp` (8 МБ) задают размер явно — оба учтены.

Бюджет памяти при `jobs` воркерах: `32 МБ` (поток Job) + `8 МБ × (jobs − 1)`
(например, 88 МБ при jobs=8). `INITIAL_MEMORY=64MB` +
`ALLOW_MEMORY_GROWTH=1` это покрывает; при желании для wasm можно уменьшить
`kWorkerStackBytes`/стек Job.

## Персистенция (IDBFS)

Проверено в браузере (`test-persist.mjs`, постоянный профиль Chromium):
`FS.mount(IDBFS, {}, '/persist')` + `FS.syncfs(true)` при загрузке,
`FS.syncfs(false)` после записи; файл, записанный в запуске 1, читается в
запуске 2 (`PERSIST: PASS`). `IDBFS` подключается `-lidbfs.js`, обёртка
`--pre-js idbfs-pre.js` вешает на `Module` асинхронные методы
`csolvePersistMount/Sync/Probe` (внутри фабрики `FS`/`IDBFS` в области
видимости).

Следствие для этапа 2: `Session` хранит состояние в
`gui::configDir()/web-state.json`; в wasm `configDir()` нужно направить в
точку монтирования IDBFS (ветка `#if defined(__EMSCRIPTEN__)` или
`CSOLVE_GUI_CONFIG`), а `syncfs(false)` вызывать после сохранения состояния.

## Что осталось проверить на этапе 1–3

* Реальный слой `Session`/`gui::Job` в WASM: поток Job (32 МБ стека) +
  пул pthread (8 МБ на воркер) — бюджет памяти покрыт
  `INITIAL_MEMORY=64MB` + рост; проверить в рабочем мосте.
* `gui::settings.cpp` (`configDir()`) направить в IDBFS-монтирование
  (`web-state.json`), `syncfs(false)` после сохранения состояния.
* Экспорт в браузер: виртуальные пути MEMFS → Blob/download (через шим, без
  правок Vue).
* Внешние `--tables DIR` в браузере недоступны — только встроенные наборы.

## Вывод

WASM-сборка ядра жизнеспособна и воспроизводит нативные числа; транспорт
**A1** (модуль в Web Worker, `-pthread`, пул потоков, COOP/COEP) — рабочий.
Можно переходить к этапу 1 (рефакторинг роутинга `webui/server.cpp` в общий
транспортно-нейтральный диспетчер).

## Этапы 1–2

Рефакторинг API в транспортно-нейтральный диспетчер (`webui/api_dispatch`)
и WASM-мост `csolve-wasm` — см. `docs/wasm-bridge.md` (там же — грабли с
`noExitRuntime` и `NODERAWFS`).
