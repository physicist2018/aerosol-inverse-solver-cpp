# Архитектура `aerosol-inverse-solver-cpp`

Документ описывает устройство проекта: конвейер расчёта, слои и модули, типы
данных, модель параллелизма и точки расширения. Краткое описание
пользовательских возможностей — в [`README.md`](../README.md), план
распараллеливания — в [`PARALLELIZATION_PLAN.md`](../PARALLELIZATION_PLAN.md).

## 1. Назначение

`aerosol-inverse-solver-cpp` восстанавливает распределение объёма частиц по размерам `dV/dln r`
по оптическим измерениям (β — обратное рассеяние, α — ослабление, δ_l —
линейная деполяризация) методом регуляризованной обратной задачи. Решение —
ансамбль по окнам `(m, r0, r1, degree)`: для каждого окна решается СЛАУ с
неотрицательностью и регуляризацией гладкости, затем решения ранжируются по
невязке и усредняются.

Проект — переписывание `csolve-go` на C++23 с Eigen; сохранены численные
алгоритмы, форматы вход/выход и структура отчётов.

## 2. Конвейер расчёта

```mermaid
flowchart TD
    IN[Вход: JSON измерений / batch TXT / демо] --> PREP
    PREP[prepareRun: таблицы, покрытие r, ядра K, DepolSet] --> DESIGN
    DESIGN[designBuild: матрицы A для всех окон + s0/cond] --> SCAN
    SCAN[scanVariants: gamma + решение по каждому окну] --> RANK[ранжирование: невязка, depol, S alt]
    RANK --> ENS[ensemble: лучшие решения, огибающие, сглаживание]
    ENS --> PROF[profile: моменты, моды, delta_l, спектры]
    PROF --> OUT[вывод: консоль, JSON, графики, .docx/.odt]
```

Этапы соответствуют `enum class Stage` в `src/progress.hpp`
(`Prepare`, `Design`, `Scan`, `Output`, `Spectra`, `Done`) и используются для
прогресса в CLI-логах и GUI.

| Этап | Основная функция | Сложность (порядок) |
|---|---|---|
| Подготовка | `prepareRun` (`src/prepare.cpp`) | загрузка таблиц по `nM` |
| Сборка матриц | `designBuild` (`src/design.cpp`) | `nM·nW·(nch·nodes·nu + SVD)` |
| Перебор решений | `scanVariants` (`src/inverse.cpp`) | `nM·nW·ngamma·SVD` (для `cv`) |
| Ранжирование | `rankByDepol`, `applyLidarConstraint` | `nM·nW·nλ` |
| Ансамбль/профиль | `ensemble`, `profileFinalize` | `nM·nW` |
| Вывод | `report`, `plot`, `report_doc` | I/O |

## 3. Слои и модули

Исходники модели лежат в `src/` (приватные) и в `include/csolve/` (публичный
API слоя). Заголовки в `include/csolve/<layer>/<name>.hpp` — это тонкие shim-ы,
которые `#include` «настоящий» файл из `src/<name>.hpp`. В UI/CLI/тестах
всегда используется публичная форма с префиксом `csolve/<layer>/`, а CMake
для каждого библиотечного таргета объявляет `src` как `PRIVATE` — попытка
пролезть напрямую ломает компиляцию.

```
include/csolve/core/   численные методы, типы данных, оркестрация
                       (args, basis, batch, common, console, depol,
                       design, ensemble, inverse, kernels, linalg,
                       measurement, mixture, monotone, parallel, prepare,
                       profile, progress, run_reporter, service,
                       smoothing, spectra, spline, stats, types, ...)
include/csolve/data/   ввод-вывод (batch_io, embedded, json, json_value,
                       tables, batch_write)
include/csolve/render/ SVG/документы (batch_report, plot, plot_internal,
                       report, report_doc)
include/csolve/app/    оркестрация UI (batch_run, export_service, policy,
                       process_memory, run_controller, stage_name,
                       view_models, worker_thread, workspace_json,
                       workspace_state, ...)
```

Внутренние заголовки (`src/*.hpp`) доступны только из своих таргетов:

```
src/common.*      константы, сетки, интерполяция, формат %.6g
src/spline.*      кубический сплайн not-a-knot (+ evalHint)
src/linalg.*      SVD-МНК (lstsq), NNLS (Lawson–Hanson), нормальные
                  уравнения + LLT/LDLT (--solver chol), ленточный Холецкий
src/basis.*       Гаусс–Лежандр, B-сплайны, геометрия окон/бинов
src/tables.*      разбор data.txt, каталоги mre_*_mim_*, кэш таблиц
src/embedded.*    встроенные таблицы (контейнер CSB1) в бинарнике
src/kernels.*     K(r), порядок ядра
src/design.*      матрицы A для всех (m, окно)
src/inverse.*     выбор γ (fixed/cv/err), перебор (m, r0, r1)
src/ensemble.*    усреднение по лучшим решениям
src/smoothing.*   сглаживающий сплайн
src/stats.*       моменты и логнормальные моды
src/depol.*       S11/S22, δ_l, ограничение δ_l, ранжирование
src/spectra.*     α(λ), β(λ), S(λ), δ_l(λ)
src/mixture.*     смесь sphere+X, смешанные ядра и δ_l
src/prepare.*     таблицы/покрытие/ядра для прогона
src/profile.*     итоговый профиль (δ_l, спектры, моменты)
src/plot*.        публичный API графиков и нативный SVG-рендерер
src/batch.*       пакетный режим, ограничение S(alt), файлы и графики
src/json.*        минимальный JSON-парсер/писатель
src/service.*     computeRun + экспорт, общие для CLI и GUI
src/progress.hpp  стадии, прогресс и кооперативная отмена
src/parallel.hpp  parallelFor (пул воркеров) и resolveJobs
src/args.*        командная строка и общая валидация
src/report*.      консольный отчёт и .docx/.odt (ZIP, XML, SVG)
src/run.*         конвейер CLI и main
```

### Разделение ответственности

- **Ядро (`csolve_core`)** — численные методы и оркестрация, без привязки к
  UI. Статическая библиотека, линкуется с Eigen и `Threads`. Публикует только
  `include/csolve/core/` (PUBLIC); `src/` — PRIVATE.
- **Данные (`csolve_data`)** — парсеры/писатели JSON и batch-файлов.
  Публикует только `include/csolve/data/`.
- **Рендер (`csolve_render`)** — безголовый SVG/документ. Публикует только
  `include/csolve/render/`.
- **Прикладной слой (`csolve_app`)** — оркестрация, общая для всех UI
  (CLI, GUI, webui). Публикует `include/csolve/app/` + `app/`; `src/` и
  `gui/` — PRIVATE.
- **CLI (`aerosol-inverse-solver-cpp`)** — тонкая обёртка `cli/main.cpp` →
  `runMain` (`cli/run.cpp`). Использует только публичные заголовки ядра и
  `csolve::app::*`.
- **GUI (`aerosol-inverse-solver-cpp-gui`)** — отдельный бинарник (Dear ImGui + ImPlot), вызывает
  тот же `computeRun`/`runBatch` в фоновом потоке (`gui/job.cpp`), поэтому
  UI не блокируется, а отмена/прогресс идут через `CancelToken`/`ProgressFn`.
- **Тесты** — `tests/`, собираются как `csolve_tests`. Для публичных
  заголовков используют префикс `csolve/<layer>/`; для тестовых
  хелперов (`tests/test_util.hpp`, `tests/accuracy_util.hpp`) — bare-инклуды
  через `target_include_directories(... PRIVATE tests)`.

## 4. Оркестрация: три точки входа

| Вход | Функция | Особенности |
|---|---|---|
| CLI одиночный | `computeRun` (`src/service.cpp`) | демо или JSON, одна высота |
| CLI пакетный | `runBatch` (`src/batch.cpp`) | профиль по высотам, лидарное ограничение S |
| GUI | `gui::Job` → `computeRun`/`runBatch` | фоновый поток, прогресс/отмена |

Все три используют одни и те же `prepareRun` → `designBuild` → `scanVariants`
→ профиль/вывод.

## 5. Ключевые типы данных

- **`Mat` / `Vec`** (`src/common.hpp`) — `Eigen::Matrix<double, Dynamic, …>`
  с ограничением `maxRows`, `maxCols`, поэтому память внутри объекта (стек),
  размеры динамические в пределах максимума. `nch ≤ 32`, неизвестных `≤ 64`,
  строк `≤ 96`. Это убирает аллокации в горячих циклах.
- **`Design`** (`src/design.hpp`):
  - `A` — один плоский массив `[nM][nW][nch][nu]`, блок доступен через
    `Design::block(im, iw)`; предвычислен один раз;
  - `s0` — спектральная норма блока (масштаб `γ`), `cond` — число
    обусловленности; `geom[w]` — квадратура/базис окна.
- **`DesignSummary`** (`src/design.hpp`) — slim-вид `Design`, который
  `RunResult` хранит после `computeRun`: `geom`, `mRe`/`mIm` по моделям,
  `r0`/`r1` по окнам, `s0`/`cond` по `(m, w)`, `nM`/`nW`/`kernelOrder`.
  Без `A`, `degree`, `sfrac` и без лишних `bool`/`int`. View-модели
  (`webui/view_model.cpp`, `gui/plot_views.cpp`) и CLI-batch отчёт
  (`app/batch_run.cpp`) читают `r.designSummary.*`.
- **`Solution` / `Solutions`** (`src/inverse.hpp`) — одно решение окна
  (`C`, `err`, `gFit`, `γ`, `mRe/mIm`, `r0/r1`, `id`) и их контейнер.
- **`DepolProj` / `DepolCons`** (`src/depol.hpp`) — предвычисленные проекции
  S11/S22 на базис и строки ограничения по измеренной δ_l.
- **`TableSource`** (`src/tables.hpp`) — источник таблиц (файлы/встроенные) с
  кэшем `std::map`; **не потокобезопасен** при конкурентном `get`.

## 6. Модель параллелизма

Ключевой принцип: **один уровень параллелизма**, только на самых дорогих
независимых циклах. Внешняя оркестрация (фазы, высоты batch, вывод файлов)
последовательная — это исключает oversubscription и сохраняет порядок вывода.

### 6.1. Где параллелим

- `designBuild` (`src/design.cpp`) — по `nM·nW` блокам; каждый блок считает
  локальную `Ab` и `svdNormCond`, пишет в свой слот `A/s0/cond`.
- `scanVariants` (`src/inverse.cpp`) — по `t = im·nW + iw`; внутри —
  последовательный подбор `γ`, запись в `out.sol[t]`.

### 6.2. `parallelFor` (`src/parallel.hpp`)

- **Динамическое распределение**: задачи берутся через
  `std::atomic<int>::fetch_add`, поэтому итерации разной стоимости
  (fixed vs `cv`) балансируются автоматически.
- **Число потоков**: `nth = clamp(jobs, 1, n)`; при `nth == 1` всё выполняется
  inline на вызывающем потоке (нужно для тестов и отладки).
- **Исключения**: первый `std::exception_ptr` запоминается, остальные воркеры
  останавливаются флагом; после `join` он пробрасывается в вызывающий поток.
- **Отмена**: `CancelToken` (атомарный флаг) проверяется на границе каждой
  итерации; после `join` при отмене бросается `RunCancelled`.
- **Прогресс**: счётчик завершённых задач, троттлинг (~200 отчётов) и мьютекс,
  поэтому колбэк можно вызывать из воркеров; доля монотонна.
- **Стек воркеров**: на POSIX — `pthread` со стеком 8 МБ, т.к. SVD по
  стековым `Mat` требует больше дефолтных 512 КБ. На Windows — `std::thread`.

### 6.3. Детерминизм

Общих накопителей и редукций нет: каждая итерация полностью независима и
пишет в собственный индекс. Сортировка решений выполняется после цикла и
стабильна. Итог **бит-в-бит** совпадает при `--jobs 1` и `--jobs N` (проверено
сравнением JSON). Арифметика каждой итерации идентична последовательной
версии.

### 6.4. Потокобезопасность

- `Mat`/`Vec` — локальные для итерации, без общей памяти.
- `Eigen::JacobiSVD` — без глобального состояния.
- `Spline::evalHint` — `const`, мутирует только локальный `hint`.
- `Console` — защищён мьютексом (на случай вызовов из воркеров).
- **Не** потокобезопасны и не вызываются из воркеров: `TableSource::get`
  (мутирует кэш), `Console`-захват в GUI идёт через потокобезопасный
  `LogStream`.

## 7. Численные методы (кратко)

- **`lstsq`** (`src/linalg.hpp`) — SVD-МНК с отсечкой малых сингулярных чисел
  `rcond = ε·max(m,n)` (как `numpy.lstsq`).
- **`nnls`** (`src/linalg.cpp`) — активного множества (Lawson–Hanson);
  используется для неотрицательных приращений и режима `monotone`.
- **Решатель (`--solver svd|chol|qr`)** — по умолчанию SVD (ранг-раскрывающий
  `lstsq`). Работает для обоих методов (`monotone` и `spline`).
  - `chol`: нормальные уравнения `M = augᵀaug`, `b = augᵀb` (на окно
    кэшируются `G = AᵀW²A`, `b0 = AᵀW²g`, `DtD`, тогда `M(γ) = G + γ²DtD`),
    решаемые LLT → LDLT; при `cond(aug) ≳ 1e5` или `γ = 0` — SVD-откат.
  - `qr`: метод наименьших квадратов без нормальных уравнений —
    `Eigen::ColPivHouseholderQR` по `aug` (и по активным подмножествам в NNLS);
    при вырожденном ранге — SVD-откат (min-norm).
  - CV-оценки: SVD для `svd`/`chol` (стабильный выбор `γ`), QR для `qr`
    (устойчив и ~3× быстрее на `cv`).
- **Регуляризация** — расширенная система `[W A; γ D] c = [W g; 0]`
  (`buildAug`), где `D` — оператор гладкости порядка `regOrder` (0/1/2).
- **Выбор `γ`** — `fixed` (доля `||A||`), `cv` (LOO-кросс-валидация,
  закрытая форма или brute force), `err` (минимум невязки).
- **Ранжирование** — по средней относительной невязке, с опциональным
  учётом деполяризации (`func`/`rank`) и гладкости `S=α/β` по высоте.

## 8. Память и производительность

- `Design::A` — `nM·nW·nch·nu·8` байт; при больших сетках это сотни МБ, и
  масштабирование упирается в память/bandwidth (естественный предел
  параллелизма).
- Стековые `Mat` избегают аллокаций, но увеличивают расход стека на поток
  (учтено в `parallelFor`).
- Возможные дальнейшие оптимизации: сборка блока через GEMM
  (`A = K·diag(w)·B`), хойстинг `exp(evalHint)`, вычисление только `σ_max`
  там, где нужен лишь масштаб `s0`.

## 9. Тестирование

- `csolve_tests` — unit + сквозные тесты (`tests/`), запуск
  `ctest --test-dir build` или `./build/csolve_tests`.
- Тесты вызывают ядро с `jobs = 1` по умолчанию (детерминизм, отладка);
  многопоточный путь проверяется через `computeRun` (авто-`jobs`) и
  сравнением `--jobs 1` vs `--jobs N`.

## 10. Точки расширения

- **Новый метод инверсии** — реализовать в `design`/`inverse`, прокинуть
  `Method` в `args`.
- **Новый этап конвейера** — функция + вызов в `computeRun`/`runBatch` +
  `Stage` для прогресса.
- **Новый бэкенд вывода** — по аналогии с `plot_internal.cpp`.
- **Параллелизация нового цикла** — обернуть независимый цикл в
  `parallelFor(n, jobs, cancel, body, progress)` при условии, что итерации
  не делят изменяемое состояние.
- **Новый заголовок модели** — добавить в `src/<layer>/` и сделать тонкий
  shim в `include/csolve/<layer>/<name>.hpp`. После этого заголовок виден
  только через `csolve/<layer>/...`; `src/<layer>/` остаётся `PRIVATE` в
  CMake, так что фронтенд не сможет втянуть его через относительный путь.
- **Новый UI** — собрать отдельный таргет (как `csolve_cli`/`csolve_gui_lib`/
  `csolve_webui_lib`), линковать `csolve_app` и подключать только
  `csolve/<layer>/...`. Локальные заголовки UI (внутри `cli/`, `gui/`,
  `webui/`) остаются PRIVATE — их нельзя реэкспортировать.

## 11. Ограничения

- `--tui` не переносился (есть GUI).
- Внутренний бэкенд графиков — только SVG.
- Сжатые `.gz` таблицы не читаются.
- Windows-сборка не увеличивает стек воркеров (используется дефолтный
  `std::thread`); при необходимости добавляется платформенная ветка.

## 12. Слои после рефакторинга `core/UI`

Разделение слоёв после `docs/REFACTORING_CORE_UI.md` (фазы 1–3):

| CMake target | Исходники | Что в нём живёт |
|--------------|-----------|-----------------|
| `csolve_core` | `src/` (чистые вычисления) | Численные алгоритмы, оркестрация (`computeRun`), `MeasurementInput`, `Profile`, `BatchInput`, `RunRequest`/`RunResult`, `CancelToken`, `RunReporter`/`ProgressFn`. Не знает о JSON I/O и тем более о UI. |
| `csolve_data` | `src/batch_io.*`, `src/parse_*.*`, `src/json_value.*`, `src/measurement_io.*` | Парсеры/писатели JSON, batch-текста, workspace JSON, `MeasurementInput` ↔ JSON. Зависит только от `csolve_core`. |
| `csolve_render` | `src/batch_report.*`, `src/plot*.`, `src/report*.` | Безголовый рендер отчётов/графиков (SVG/.docx/.odt), `BatchReport`. Зависит только от `csolve_core`/`csolve_data`. |
| `csolve_app` | `app/*`, `gui/settings.cpp` | Общий прикладной слой: `RunController`/`LogBuffer`, `policy.{hpp,cpp}` (`prepareSingleRequest`, `prepareBatchArgs`, `autoSaveSingle`, `writeBatchReport`), `export_service.{hpp,cpp}`, `view_models.{hpp,cpp}` (общие строители для GUI/CLI/web), `batch_run.{hpp,cpp}` (`runBatch`/`runBatchFrom`), `workspace_json.{hpp,cpp}` и `WorkspaceState`. |
| `csolve_cli` | `cli/*` | Только CLI-адаптер: `parseArgs`, `usageText`, `runMain`. |
| `csolve_imgui`/`csolve_implot` | vendor | Чужие статические библиотеки. |
| `csolve_gui_lib` | `gui/*` (кроме `settings.cpp`) | Dear ImGui + ImPlot визуализация: `App`, `plot_views.cpp`, диалоги, сериализация в `gui::App::loadSettingsFromDisk` и т.п. |
| `csolve_webui_lib` | `webui/*` (кроме `json_value.hpp`) | `Session` (теперь тонкий клиент: дублирует только `WorkspaceState` + результат), `view_model.cpp` (использует `csolve::app::view::*`), HTTP-роутер. |
| `csolve-webview` | `webui/webview_*` | Обёртка WebView, вызывает `csolve_webui_lib`. |
| `csolve_layers` | `tools/check_layers.py` | Проверяет, что слои не пересекают границ (включается в ctest). |

### Поток данных (один на все UI)

```
Args / MeasurementInput / BatchInput           csolve_core (computeRun / runBatchFrom)
   ▲                                                   │
   │                                                   ▼
   │                                             RunResult / BatchResult
   │                                                   │
   ▼                                                   ▼
WorkspaceState (JSON)  ◀────── workspace_json ─────▶ view_models (csolve::app::view::*)
   │                                                   │
   │  RunController (log + status)                     ▼
   │      │                                       JSON / SVG / .docx / .odt
   ▼      ▼
  Session / App / CLI loop
```

Все UI читают лог и статус из одного места — `csolve::app::RunController` —
через `takeLogSince(since)` / `status()`. Front-end хранит только сериализуемое
состояние (`WorkspaceState`); потоковый вывод и консольный лог централизованы.

### Точки расширения после рефакторинга

- Новый UI: реализовать `App` (как `gui::App`) с `csolve::app::RunController`
  + `WorkspaceState`. Никаких изменений в `csolve_core`/`csolve_data` не нужно.
- Новый формат входа: добавить парсер в `csolve_data` и адаптер `inputFrom*`
  в `csolve::app::policy`.
- Новый формат выхода: добавить рендерер в `csolve_render` и `export*` хелпер в
  `csolve::app::export_service`.
