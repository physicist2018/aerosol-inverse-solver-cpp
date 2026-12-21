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

## Что осталось проверить на этапе 1–3

* Реальный слой `Session`/`gui::Job` в WASM: `WorkerThread` создаёт поток со
  стеком 32 МБ (`pthread_attr_setstacksize`), `parallel.hpp` — 8 МБ на
  воркер. Проверить, как Emscripten учитывает размер стека через
  `pthread_attr_setstacksize`, и подобрать `-sINITIAL_MEMORY` /
  `-sDEFAULT_PTHREAD_STACK_SIZE` / стек-константы для wasm.
* `gui::settings.cpp` (`configDir()`) и `web-state.json` в MEMFS: персист
  через IDBFS или отключение восстановления состояния.
* Экспорт в браузер: виртуальные пути MEMFS → Blob/download (через шим, без
  правок Vue).
* Внешние `--tables DIR` в браузере недоступны — только встроенные наборы.

## Вывод

WASM-сборка ядра жизнеспособна и воспроизводит нативные числа; транспорт
**A1** (модуль в Web Worker, `-pthread`, пул потоков, COOP/COEP) — рабочий.
Можно переходить к этапу 1 (рефакторинг роутинга `webui/server.cpp` в общий
транспортно-нейтральный диспетчер).
