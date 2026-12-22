# Рефакторинг: вычислительное ядро, UI-слои и потоки данных

**Статус:** отчёт и план реализации; исходный код программы в рамках подготовки
документа не изменялся.
**Ветка:** `docs/core-ui-refactoring-plan`
**Проект:** `aerosol-inverse-solver-cpp` (C++23, CMake, Eigen).

---

## 1. Резюме

### 1.1. Что требуется

1. Вынести вычислительное ядро в отдельный модуль (рассмотреть вариант
   статической библиотеки).
2. Сделать так, чтобы все UI-интерфейсы использовали именно это ядро, а не
   собственную логику и внутренности.
3. Унифицировать потоки данных между ядром и интерфейсами.

### 1.2. Главный вывод

Проект уже содержит статические библиотеки `csolve_core`, `csolve_applib` и
`csolve_webui_core`, но текущие границы не соответствуют поставленной цели:

- **`csolve_core` — не вычислительное ядро, а монолит.** В нём одновременно
  находятся численные методы, парсинг CLI-аргументов, чтение/запись файлов,
  JSON-ввод/вывод, SVG-рендерер, генератор `.docx/.odt`, консольный отчёт и
  batch-вывод. Из-за этого «чистое вычисление» нельзя использовать или
  собрать отдельно, а UI получает доступ ко всем внутренностям.
- **`csolve_applib` — фактически GUI-библиотека, а не общий прикладной слой.**
  В ней лежат файлы из каталога `gui/` (`job.cpp`, `settings.cpp`), а
  `webui` подключает их через include-каталог `gui`. Есть обратная по смыслу
  зависимость web-слоя от GUI-каталога.
- **Оркестрация, сериализация, экспорт и представления продублированы** между
  CLI, Dear ImGui и web/WASM. Одинаковые функции реализованы в `gui/app*`,
  `webui/session.cpp`, `webui/state_json.cpp`, `webui/view_model.cpp`,
  `gui/settings.cpp`, `gui/plot_views.cpp`, `applib/tasks.cpp` и `src/run.cpp`.
- **Потоки данных различаются для каждого интерфейса:** три разных способа
  запуска, три способа ведения лога/статуса, разные форматы состояния,
  временные файлы для batch, разная обработка путей экспорта.
- **Часть вычислений и побочных эффектов смешана:** `runBatch` сам пишет
  файлы, строит графики и отчёт; `computeRun` печатает пользовательский отчёт
  и возвращает вместе с результатом структуры, предназначенные для вывода.

Поэтому это не задача «создать библиотеку с нуля», а задача **разделить
монолит на слои с явными зависимостями и убрать дублирование UI-логики**.

### 1.3. Предлагаемое решение (кратко)

- Оставить **статические библиотеки** (явно `STATIC`) и разбить их на слои:

  | Слой | Библиотека | Ответственность |
  |---|---|---|
  | Ядро | `csolve_core` | Численные методы, доменные модели, конвейер расчёта. Без файловой системы, без рендеринга, без CLI/UI. |
  | Данные | `csolve_data` | Таблицы (файлы + встроенные), JSON/TXT-форматы, чтение/запись данных. |
  | Представление | `csolve_render` | SVG-графики, консольный отчёт, `.docx/.odt`. |
  | Приложение | `csolve_app` | Состояние рабочего пространства, единая сериализация, `RunController`, валидация/политики, экспорт, view-модели. |
  | UI-адаптеры | CLI, `csolve_gui_lib`, `csolve_webui_core`, `csolve_webui_lib` | Только отображение/транспорт: аргументы CLI, ImGui, HTTP/WASM JSON API. |

- Все UI (CLI, ImGui, web, WebView, WASM) работают через **один и тот же
  прикладной слой**: один контроллер запуска, один лог/прогресс, один экспорт,
  одни view-модели и одна схема состояния.
- Поток данных становится однонаправленным:
  `источник → разбор → WorkspaceState → RunController → ядро → результат →
  view-модели (UI) / ExportService (файлы)`.

### 1.4. Последовательность работ

| Фаза | Содержание | Оценка |
|---|---|---|
| 0 | Базовая линия, characterization-тесты, проверка слоёв | 1–2 дня |
| 1 | Выделение общего прикладного слоя (`csolve_app`): контроллер, политики, экспорт, пути; убрать зависимость webui от `gui/` | 4–6 дней |
| 2 | Разделение монолита `csolve_core` на `core / data / render`; чистый `computeRun`/`computeBatch` | 6–9 дней |
| 3 | Единая модель состояния и сериализация, единые view-модели, единый лог/статус, batch без временных файлов | 6–8 дней |
| 4 | Опционально: публичные заголовки/каталоги, декомпозиция `Args`, схема полей, оптимизации памяти | 4–8 дней |

Итого минимальный результат по всем трём пунктам — после фаз **0–3**
(ориентировочно 17–25 человеко-дней разработки и сопутствующего тестирования).

---

## 2. Текущее состояние

### 2.1. Существующие цели CMake

Из `CMakeLists.txt` и `webui/CMakeLists.txt`:

| Цель | Тип | Состав | Назначение | Проблема |
|---|---|---|---|---|
| `csolve_core` | `STATIC` (по умолчанию) | `src/*.cpp` (31 файл), включая `run`, `args`, `plot`, `report_doc`, `batch_output`, `json`, `embedded` | «ядро» | Смешаны вычисления, I/O, рендеринг, отчёты, CLI. `PUBLIC` include-каталог `src` отдаёт UI все внутренности. |
| `csolve_applib` | `STATIC` | `gui/job.cpp`, `gui/settings.cpp`, `applib/tasks.cpp` | общий слой для GUI/Web | Находится частично в `gui/`, `PUBLIC` include-каталоги `src gui applib`. Web зависит от `gui/`. |
| `csolve_gui_lib` | `STATIC` | `gui/app*.cpp`, `plot_views.cpp`, `file_dialog.cpp`, `fonts.cpp` | ImGui UI | Тянет ImGui/ImPlot; вызывает внутренности ядра напрямую. |
| `csolve_webui_core` | `STATIC` | `session.cpp`, `view_model.cpp`, `state_json.cpp`, `api_dispatch.cpp` | web-ядро | Дублирует модель состояния и view-логику; зависит от `csolve_applib` и `csolve_core`. |
| `csolve_webui_lib` | `STATIC` | `server.cpp`, `launcher.cpp`, `selftest.cpp`, `webui_assets.cpp` | HTTP/WebView адаптеры | В целом слой адаптера корректен. |
| `aerosol-inverse-solver-cpp` (`csolve`) | executable | `src/main.cpp` → `runMain` в `src/run.cpp` | CLI | Сам CLI-конвейер находится внутри `csolve_core`. |
| `aerosol-inverse-solver-cpp-gui` (`csolve-gui`) | executable | `gui/main_gui.cpp` | ImGui | — |
| `aerosol-inverse-solver-cpp-web` (`csolve-web`) | executable | `webui/main_web.cpp` | HTTP-сервер | — |
| `aerosol-inverse-solver-cpp-webview` | executable | `webui/webview_main.cpp` + платформенный glue | WebView | — |
| `csolve-wasm` | executable (Emscripten) | `webui/wasm_api.cpp` | WASM-мост | Линкует весь `csolve_core`, включая файловый ввод-вывод, SVG и docx-генератор. |
| `csolve_tests` | executable | `tests/*.cpp` | тесты | Ссылается на `csolve_core` и `csolve_applib`. |

### 2.2. Что находится внутри `csolve_core`

`CMakeLists.txt:143–177` перечисляет в одной библиотеке:

| Категория | Файлы | Что делает | Должно быть в слое |
|---|---|---|---|
| Численные примитивы | `common.*`, `spline.*`, `linalg.*`, `basis.*`, `monotone.*`, `smoothing.*`, `stats.*`, `parallel.hpp`, `progress.hpp`, `types.hpp` | Сплайны, SVD/NNLS/Холецкий, базисы, параллелизм | `csolve_core` |
| Доменная математика | `kernels.*`, `design.*`, `inverse.*`, `ensemble.*`, `depol.*`, `spectra.*`, `mixture.*`, `profile.*`, `prepare.*` | Ядра, матрицы, перебор, ансамбль, профиль, спектры, смеси | `csolve_core` (после отвязки от `Console`/`TableSource`) |
| Загрузка таблиц | `tables.*` (разбор, каталог, кэш `TableSource`), `embedded.*` + сгенерированный `embedded_bases.cpp` | Чтение `data.txt`, каталоги `mre_*_mim_*`, встроенные таблицы | `csolve_data` + интерфейс в `csolve_core` |
| Форматы данных | `json.*` (вход измерений и запись результата), `batch_io.cpp` | Парсинг/сериализация JSON и TXT | `csolve_data` |
| Запись batch-файлов | `batch_output.cpp` | `dist_*.txt`, `spectrum_*.txt`, `moments.txt`, `refractive.txt`, … | `csolve_data` / `csolve_app` (экспорт) |
| Графики и отчёты | `plot.*`, `plot_internal.*` (+ `third_party/signalsmith-plot`), `report.*`, `report_doc.*` | SVG-рендерер, консольный отчёт, `.docx/.odt` | `csolve_render` |
| CLI и опции | `args.*` (`parseArgs`, `usageText`, `validateArgs`), `run.*`, `main.cpp` | Разбор argv, справка, запуск CLI | CLI-адаптер / `csolve_app` |
| Оркестрация с побочными эффектами | `service.cpp` (`computeRun` + `exportJson/exportPlots/exportReport`), `batch.cpp` (`runBatch` пишет файлы/графики/отчёт) | Конвейер + экспорт + отчёт | `compute*` → `csolve_core`; экспорт → `csolve_app` |
| Логирование | `console.*` | Потоки вывода, захват текста для отчёта | интерфейс логгера в ядре; `Console` — адаптер в `csolve_app`/`csolve_support` |

Следствие: любой, кто хочет использовать расчёт, обязан линковать (и
компилировать) также SVG-рендерер, ZIP/XML-генератор отчётов, файловый I/O и
CLI-парсер. В WASM-сборку попадает тот же объём.

### 2.3. Зависимость UI от внутренностей и дублирование

Факты из кода:

1. **Все UI включают внутренние заголовки ядра напрямую.**
   `csolve_core` имеет `target_include_directories(csolve_core PUBLIC src)`
   (`CMakeLists.txt:178`), поэтому `gui/*` и `webui/*` включают `design.hpp`,
   `inverse.hpp`, `spectra.hpp`, `ensemble.hpp`, `tables.hpp` и т.д.
   В частности:
   - `gui/plot_views.cpp` включает `ensemble.hpp`, `spectra.hpp`,
     `report_doc.hpp` и работает с `csolve::Profile`, `Design`, `Solutions`,
     `Spectra` напрямую;
   - `webui/view_model.cpp` включает `design.hpp`, `ensemble.hpp`,
     `spectra.hpp`, `stats.hpp` и также вычисляет кривые, шкалы и подписи;
   - `webui/session.cpp` включает `mixture.hpp`, `parallel.hpp`, `plot.hpp`,
     `settings.hpp`;
   - `webui/server.cpp`, `main_web.cpp`, `wasm_api.cpp` даже без прямой
     необходимости получают транзитивно почти все заголовки ядра.

2. **Обратная зависимость webui → GUI.**
   `webui/session.hpp:20` включает `"job.hpp"` — файл из `gui/`;
   `webui/session.cpp:18` включает `"settings.hpp"` и использует
   `gui::configDir()` (строка 68). `csolve_applib` публикует include-каталог
   `gui` (`CMakeLists.txt:203`). Это нарушение направления слоёв: web-слой
   зависит от каталога desktop-GUI.

3. **Дублирование `stageName`.** Одинаковая локализованная функция
   `stageName(Stage)` есть в `gui/app.cpp:35–51` и `webui/session.cpp:34–49`.

4. **Дублирование валидации и правил запуска.**
   - `gui/app_actions.cpp:39–122` (`startSingle`/`startBatch`) и
     `webui/session.cpp:369–446` (`startRun`) почти построчно повторяют:
     `validateArgs`, проверку `isMixedType` + внешние таблицы, проверку наличия
     каналов/профиля, запись batch-текста во временный файл, вызов
     `prepareBatchArgs`.
   - **Различается порядок:** GUI вызывает `validateArgs` → `normalizeArgs`
     (`gui/app_actions.cpp:43–54`), web — `normalizeArgs` → `validateArgs`
     (`webui/session.cpp:376–382`). Это потенциальный источник расхождений
     поведения.
   - Для batch создаются разные временные файлы:
     `csolve_gui_batch.txt` (`gui/app_actions.cpp:93`) и
     `csolve_web_batch.txt` (`webui/session.cpp:423`). Возможны коллизии и
     лишний round-trip через диск.

5. **Дублирование экспорта.**
   - `gui/app_actions.cpp:220–350` (`saveSingleResult`,
     `exportJsonResult`, `exportPlotsResult`, `exportReportResult`,
     `exportBatchReportResult`) и `webui/session.cpp:609–739`
     (`exportJson`, `exportPlots`, `exportReport`, `exportBatchReport`)
     повторяют логику выбора путей, форсирования SVG, переиспользования
     `lastSingleFigures_`, сбора лога/предупреждений.
   - GUI/Web напрямую вызывают `csolve::writeJsonResult`/`exportPlots`/
     `exportReport` (например, `webui/session.cpp:616`, `645`, `696`, `700`;
     `gui/app_actions.cpp:241`, `262`, `302`, `314`). Единый сервисный слой
     `service.cpp:361–415` при этом используется не всеми и имеет другую
     обработку `outDir`/создания родительских каталогов.
   - `applib/tasks.cpp:28–42` (`forceSvgIfNeeded`) и `src/run.cpp:69–100`
     реализуют форсирование SVG по отдельности, с разными предупреждениями.

6. **Дублирование сериализации `Args`/входных данных.**
   - В `src/args.hpp:21–111` — 70 полей `Args`, включая не только параметры
     расчёта, но и вывод/графики/report/batch/CLI-служебные поля
     (`outDir`, `json`, `report`, `plotFormat`, `batchOutDir`, `help`,
     `version`, `argv`).
   - `webui/state_json.cpp:100–285` — ручное отображение `Args` в JSON и
     обратно (~79 ключей; ~103 строки `applyArgs`).
   - `gui/settings.cpp:183–540` — ещё одно ручное отображение `Args` и
     `MeasurementInput` в текстовый key=value и обратно (~357 строк).
   - Формы и клиенты: `gui/app_views.cpp` (741 строка, ~60 элементов
     управления, ~65 обращений к `args_.*`) и
     `webui/vue/components/ParamsForm.js` (282 строки).
   - `MeasurementInput`: `src/json.cpp` (парсинг/запись), 
     `webui/state_json.cpp:287–343` (JSON web-API), `gui/settings.cpp`
     (сохранение каналов/деполяризации).
   - `BatchInput`: `src/batch_io.cpp` (TXT), `webui/state_json.cpp:345–400`
     (JSON), плюс GUI/Web хранят batch-текст/флаг `batchRaw_`.
   - Два разных JSON-типа: внутренний `JValue` в `src/json.cpp:17+` и
     `webui::Json` в `webui/json_value.hpp:22–135` (второй только
     переиспользует `csolve::jnum`). Различаются API, поведение ошибок и
     представление NaN.

   Итог: добавление одного поля в `Args` требует правок как минимум в 5–6
   местах; легко получить рассинхрон (например, поле поддержано формой, но не
   сериализуется в состояние, или наоборот).

7. **Дублирование view-моделей (представление результата).**
   - `gui/plot_views.cpp` (~907 строк) рисует ImPlot, но содержит и
     вычисления представления: перевод в см⁻³ (`toCm3`), маскирование
     лог-шкалы, подписи каналов, построение сводных серий batch, кривых
     ансамбля, диагностических сеток.
   - `webui/view_model.cpp` (~514 строк) для тех же экранов формирует
     Plotly-ready JSON: `distributionOf`, `coefficientsOf`, `spectraOf`,
     `ensembleJson`, `ensembleCurveJson`, `diagnosticsJson`,
     `batchSummaryJson` и т.п.
   - Оба файла включают `design.hpp`, `ensemble.hpp`, `spectra.hpp`,
     `stats.hpp` и заново вычисляют одно и то же; например, подписи каналов
     batch и обработка `anyFinite`/`safeAt` дублируются.
   - Это означает, что логика отображения (единицы, маскирование, выбор
     кривых, форматирование подписей) живёт в двух независимых реализациях и
     может разойтись.

8. **Смешение расчёта с побочными эффектами.**
   - `src/batch.cpp:62` `runBatch` не только считает, но и:
     - создаёт выходной каталог и пишет `dist_*.txt`, `spectrum_*.txt`,
       `moments.txt`, `refractive.txt`, `errors.txt`, `delpol.txt`,
       `lidar_ratios.txt`, `sphere_fraction.txt` (`src/batch_output.cpp`);
     - строит SVG-графики (`src/batch.cpp:272+`);
     - собирает `ReportDoc` и может записать `.docx/.odt`
       (`src/batch.cpp:381`).
   - `src/batch.hpp:84` хранит `std::optional<ReportDoc> report` внутри
     `BatchResult` — результат расчёта зависит от типа отчёта и его
     генератора.
   - `src/service.cpp:134` `computeRun` печатает через `Console` описание
     опций, сообщения стадий и вызывает `reportSummary/reportMoments/
     reportDepolarization/reportModes` (строки 169–340), то есть смешивает
     вычисление и формирование консольного отчёта.
   - `src/service.cpp:78–113` `singleReportDoc` и `export*` (361–415) живут
     в том же файле/библиотеке, что и `computeRun`.
   - В ядре многие сигнатуры зависят от `Console&`:
     `scanVariants` (`src/inverse.hpp:59`), `profileFinalize`
     (`src/profile.hpp:65`), функции `depol`, `spectra`, `mixture`,
     `prepare`, `buildMixtureKernels` и др.
   - `src/tables.hpp:69–102` `TableSource` — файловый/встроенный загрузчик с
     кэшем и файловым каталогом; `Src` встроен в `RunSetup`
     (`src/prepare.hpp:22`), `MixtureData` (`src/mixture.hpp:19`),
     `DepolSet`/`profileFinalize`/`buildSpectra`. Отвязать ядро от файловой
     системы без выделения интерфейса нельзя.

### 2.4. Потоки данных «как есть»

```mermaid
flowchart TD
    CLI[CLI\nsrc/main.cpp → src/run.cpp] -->|parseArgs| CORE[csolve_core\ncomputeRun / runBatch]
    CLI -->|export*| CORE
    GUI[ImGui App\ngui/app*.cpp] -->|gui::Job → computeRun / runBatch| CORE
    GUI -->|read/write JSON, batch, settings| CORE
    GUI -->|export| CORE
    WEB[webui::Session\nHTTP/WASM adapter] -->|gui::Job → computeRun / runBatch| CORE
    WEB -->|writeJsonResult / exportPlots / exportReport| CORE
    VUE[Vue UI] -->|/api/* JSON| DISP[api_dispatch]
    DISP --> WEB
    WEB -->|view_model JSON| DISP
    GUI -->|ImPlot| VIEWS[gui/plot_views.cpp]
    WEB -->|Plotly JSON| VIEWS2[webui/view_model.cpp]
    VIEWS --> CORE
    VIEWS2 --> CORE
```

Различия потоков:

| Аспект | CLI | ImGui | Web / WASM |
|---|---|---|---|
| Запуск | синхронно `runMain` | `gui::Job` (фоновый поток), опрос в кадре `App::drainJob` | `gui::Job` + собственный `Session::pollLoop` (поток, опрос каждые 120 мс) |
| Валидация/нормализация | `parseArgs` внутри `validateArgs`, свой блок форсирования SVG (`src/run.cpp`) | `validateArgs` + `normalizeArgs` вручную + `prepareBatchArgs` | `normalizeArgs` + `validateArgs` вручную + `prepareBatchArgs` |
| Batch-вход | файл `--batch` | текст → временный `csolve_gui_batch.txt` → путь | текст → временный `csolve_web_batch.txt` → путь |
| Лог | `Console` → stdout/stderr (+ capture для отчёта) | `LogStream` → `LogBuffer` в `gui::Job` → `App::log_` (5000 строк) | `LogStream` → `Job::takeLog` → `Session::log_` (5000 строк, seq) |
| Прогресс | `ProgressFn` (в CLI не используется) | `gui::Job::progress_` под мьютексом + `monotonicProgress` | то же + stage label через собственный `stageName` |
| Результат | `RunResult` локально в `run()` | `Job::takeResult` → `App::result_`, автосохранение в `drainJob` | `Job::takeResult` в `pollLoop` → `Session::result_`, автосохранение в `finishSingleLocked` |
| Состояние/настройки | нет | `GuiSettings` (key=value) в `configDir()/settings` + периодическая запись | `web-state.json` (JSON) через `webui/state_json.cpp` |
| Экспорт | `exportJson/Plots/Report` в `run.cpp` | `App::export*Result` → `csolve::export*` | `Session::export*` → `csolve::writeJsonResult/exportPlots/exportReport` |
| Статус/ошибки | exit code + stderr | `App::status_`, `error_`, popup | `Session::status_`, `error_`, JSON |

Проблемы такого устройства:

- любое изменение правила (валидация, формат пути, автосохранение, формат
  лога, новый вид отчёта/экспорта, новое поле `Args`) нужно вносить в 2–4
  местах;
- три реализации state machine «запуск → прогресс → результат/ошибка/отмена»
  с разной степенью потокобезопасности;
- экспорт в web выполняется под `Session::mu_` (`webui/session.cpp:609–739`),
  а тяжёлая генерация графиков/отчётов может блокировать обработку HTTP-
  запросов; в GUI экспорт отчёта выполняется в кадре UI;
- `computeRun`/`runBatch` нельзя использовать как чистую функцию: они пишут
  файлы, печатают отчёт и зависят от `Console`/`TableSource`;
- WASM-сборка несёт весь монолит, включая неиспользуемые части.

### 2.5. Тесты и контракты, которые нужно сохранить

- `csolve_tests` — 113 макрозапусков `TEST(...)` в 11 файлах (численные,
  пайплайн, точность, ансамбль, отчёты, сервис, настройки, прогресс,
  параллелизм, plot_internal).
- Есть **golden-тесты текста отчёта** (`tests/test_report_text.cpp`): точные
  строки консольного отчёта зафиксированы; менять их формат при рефакторинге
  нельзя.
- `tests/test_settings.cpp` — round-trip `GuiSettings` и миграция `tableCback`.
- `tests/test_service.cpp` — `computeRun`, прогресс, отмена, экспорт,
  `BatchResult` в памяти.
- CLI: `tests/test_pipeline.cpp` (`CliJsonIntegration`, `CliReportNoPlot`,
  end-to-end, batch).
- Web: `csolve-web --selftest`, `csolve-webview --selftest`,
  `webui/selftest.cpp`; WASM-контракт зафиксирован в `docs/wasm-bridge.md`
  (те же числа демо-прогона, `/api/*`, персист).
- GUI: `csolve-gui --selftest` (`gui/main_gui.cpp:63–204`).
- Детерминизм: результат бит-в-бит одинаков при `--jobs 1` и `--jobs N`
  (см. `docs/ARCHITECTURE.md`, раздел 6.3).

---

## 3. Целевая архитектура

### 3.1. Принципы

1. **`csolve_core` — чистое вычислительное ядро.** Только численные
   алгоритмы, доменные модели и конвейер расчёта. Без `<filesystem>`,
   `<fstream>`, без SVG/`.docx`/`.odt`, без JSON-парсера пользовательских
   форматов, без CLI-аргументов, без UI-библиотек. Допустимы Eigen и
   `Threads`; логирование и прогресс — через небольшие интерфейсы/колбэки.
2. **Все UI используют только прикладной API.** CLI, ImGui, web, WebView и
   WASM не включают внутренние заголовки ядра и не реализуют собственную
   оркестрацию. Они адаптируют ввод/вывод (файлы, HTTP JSON, ImGui-формы) к
   `csolve::app`.
3. **Однонаправленные зависимости.** `core ← data`, `core ← render`,
   `core/data/render ← app ← UI`. Обратные рёбра запрещены и проверяются
   автоматически.
4. **Один владелец состояния и результата.** `WorkspaceState` + `RunController`
   в `csolve_app` — единственный источник истины для запуска, прогресса, лога,
   статуса, результата и настроек. UI хранит только локальные предпочтения
   отображения (текущая вкладка, масштаб, выбранный индекс).
5. **Один поток данных.** Вход → разбор → состояние → контроллер → ядро →
   результат → (view-модели для UI | `ExportService` для файлов). Никаких
   обходных путей «из UI прямо в файлы/ядро».
6. **Статические библиотеки.** Явные `STATIC`-цели; общие compile definitions
   распространяются через CMake targets, а не копируются по файлам.
7. **Совместимость поведения.** Текст CLI/отчётов, JSON-схемы результата и
   web-API, имена выходных файлов batch, числа WASM и детерминизм
   сохраняются; рефакторинг не меняет алгоритмы.

### 3.2. Целевые модули и зависимости

```mermaid
flowchart TD
    subgraph Core[Вычислительное ядро]
        CORE[csolve_core\nчисленные методы + доменные модели\ncomputeRun / computeBatch]
        SUPPORT[csolve_support\ntypes, common, progress,\nRunLog, Threads/Eigen]
    end
    DATA[csolve_data\nтаблицы/embedded, JSON/TXT I/O,\nTableRepository]
    RENDER[csolve_render\nSVG-графики, консольный отчёт,\n.docx/.odt]
    APP[csolve_app\nWorkspaceState, RunController,\nполитики, ExportService, ViewModels]
    CLI[CLI adapter]
    GUI[csolve_gui_lib\nImGui + ImPlot]
    WEBCORE[csolve_webui_core\nSession adapter, api_dispatch,\nview-model JSON]
    WEBLIB[csolve_webui_lib\nhttplib, webview glue, assets]
    DATA --> SUPPORT
    CORE --> SUPPORT
    RENDER --> SUPPORT
    APP --> CORE
    APP --> DATA
    APP --> RENDER
    CLI --> APP
    GUI --> APP
    WEBCORE --> APP
    WEBLIB --> WEBCORE
```

> `csolve_support` можно оформить как отдельную небольшую `STATIC`/`INTERFACE`
> библиотеку (`types.hpp`, `progress.hpp`, `parallel.hpp`, `common.*`,
> `log.hpp`/`console.*`), либо включить её содержимое в `csolve_core` как
> публичный базовый слой. Рекомендуется отдельный `csolve_support`, чтобы
> `data`/`render`/`app` не зависели от численных заголовков ядра ради общих
> типов и логов.

#### Таблица ответственности модулей

| Библиотека | Что входит | Зависит от | Чего не содержит |
|---|---|---|---|
| `csolve_support` | `types`, `common`, `progress`, `parallel`, `RunLog`/`LogEntry`, базовый `JsonValue` (если объединяем JSON), мелкие утилиты | Eigen, Threads, STL | файловая система, UI, рендеринг |
| `csolve_core` | `spline`, `linalg`, `basis`, `monotone`, `kernels`, `design`, `inverse`, `ensemble`, `smoothing`, `stats`, `depol`, `spectra`, `mixture`, `profile`, `prepare`, `computeRun`, `computeBatch`, модель таблиц (`Table`, `Channel`, `Channels`, `KTable`), модель опций расчёта | `csolve_support`, Eigen, Threads | `fstream`/`filesystem`, JSON-парсеры, `plot`, `report`, `report_doc`, CLI-парсер, `Console` как UI-поток |
| `csolve_data` | загрузчик/парсер таблиц (`TableSource`/`TableRepository`), каталог `mre_*_mim_*`, `embedded` + сгенерированный blob, `MeasurementInput` JSON-парсер/сериализатор, `writeJsonResult`, `batch_io` (TXT), форматтеры табличных файлов batch, атомарная запись/чтение файлов | `csolve_support`, `csolve_core` | рендеринг, отчёты, UI |
| `csolve_render` | `plot.cpp`, `plot_internal.cpp`, `third_party/signalsmith-plot`, `report.cpp` (текст), `report_doc.cpp` (ZIP/XML/ODT) | `csolve_support`, `csolve_core` | состояние UI, оркестрация запуска |
| `csolve_app` | `WorkspaceState` и его сериализация, `RunController` (поток/прогресс/лог/отмена/результат), `validate/normalize` и общие политики, `ExportService`, `ViewModels` для single/batch, platform-пути (`configDir`, атомарная запись), единые `stageName`/подписи | `csolve_support`, `csolve_core`, `csolve_data`, `csolve_render`, Threads | ImGui, ImPlot, httplib, WebView, CLI-флаги, файловый вывод внутри расчёта |
| `csolve_cli` (adapter) | парсер CLI (`parseArgs`, `usageText`), команда запуска single/batch, вывод `Console`, exit codes | `csolve_app` | общая бизнес-логика, дублирующие правила |
| `csolve_gui_lib` | `gui/app*` как представление над `csolve_app`, `plot_views.cpp` как рендер `ViewModels`, диалоги, шрифты | `csolve_app`, ImGui, ImPlot | прямые вызовы внутренностей `core`, свой `Job`, свои экспортные политики |
| `csolve_webui_core` | `Session` как JSON-адаптер над `WorkspaceState`/`RunController`/`ExportService`, `api_dispatch`, сериализация `ViewModels`, `Json`-адаптер | `csolve_app`, Threads | зависимость от `gui/`, модель состояния/экспорта, вычислительная логика представлений |
| `csolve_webui_lib` | HTTP-сервер, WebView glue, ассеты, selftest | `csolve_webui_core`, httplib | — |

### 3.3. Почему статические библиотеки

Рекомендация: **оставить и явно закрепить `STATIC`** для слоёв
`core`, `data`, `render`, `app`, `webui_core`, `webui_lib`.

Аргументы:

- все потребители собираются в этом же репозитории и тем же тулчейном; ABI-
  совместимость между независимо обновляемыми компонентами не требуется;
- распространение — один самодостаточный бинарник/бандл (CLI, GUI, WebView,
  WASM) с встроенными таблицами и web-ассетами; статическая линковка не требует
  rpath/DLL/SOVERSION/установки библиотек и упрощает CI и упаковку;
- для статического архива линкер подтягивает только нужные объектные файлы:
  например, `csolve-wasm` не обязан тянуть `.docx`-генератор, если он не
  нужен, а чистое приложение/тесты могут линковать только `core`/`app`;
- нет накладных расходов на экспорт символов (`__declspec(dllexport)`,
  visibility), версионирование ABI и код-сайн/бандлинг разделяемых библиотек;
- единый набор compile definitions (`CSOLVE_VERSION`,
  `CSOLVE_NO_EMBEDDED_TABLES`, `CSOLVE_EMBED_BASES`) проще контролировать
  через CMake targets, чем через ABI разделяемых библиотек.

Когда стоит пересмотреть решение:

- если появится внешний API/плагины или другой бинарник, обновляемый
  независимо, — выделить тонкий C ABI `csolve_c_api` (shared) поверх
  статических слоёв; это отдельная задача и не требуется сейчас;
- если понадобится «горячая» замена ядра без пересборки UI.

Замечания по сборке:

- сейчас `add_library(csolve_core ...)` без явного типа полагается на
  `BUILD_SHARED_LIBS`; для новых целей указать `STATIC` явно;
- `csolve_warnings` остаётся `INTERFACE` и линкуется в каждую первую сторону;
- PCH подключать к `core`/`data`/`render`/`app`/`gui`/`webui_core`, как сейчас;
- `UNITY_BUILD` оставить опцией только для `csolve_core` (с осторожностью к
  одноимённым внутренним символам);
- генерация `embedded_bases.cpp` остаётся на этапе сборки, но компилируется
  в `csolve_data`, а не в `core`.

### 3.4. Границы публичного API ядра

Цель — сделать так, чтобы UI не мог случайно залезть во внутренности.

Минимальный набор публичных сущностей `csolve_core` (заголовки-фасады,
например `include/csolve/core/api.hpp` или набор `core/*.hpp`):

```cpp
namespace csolve {

struct RunOptions;          // параметры расчёта (без CLI/UI/путей вывода)*
struct RunRequest;          // options + MeasurementInput + demo
struct RunResult;           // Solutions + Profile + Design + каналы/коэффициенты
struct BatchRequest;        // options + BatchInput
struct BatchResult;         // профили по высотам + метрики (без ReportDoc!)

struct RunLog;              // интерфейс: info/warn (реализация — Console/LogBuffer)
class TableRepository;      // интерфейс доступа к таблицам (реализация в csolve_data)

RunResult computeRun(const RunRequest&, RunLog&,
                     const CancelToken*, const ProgressFn&);
BatchResult computeBatch(const BatchRequest&, RunLog&,
                         const CancelToken*, const ProgressFn&);

}  // namespace csolve
```

\* `RunOptions`/`Args` — модель параметров; CLI-разбор, нормализация и
политики — в `csolve_app`/CLI. В первой итерации допустимо оставить единый
struct `Args` в общем слое и убрать из `core` только `parseArgs`/`usageText`,
затем (фаза 4) разделить поля на группы (`SolverOptions`, `OutputOptions`,
`BatchOptions`, …).

Требования к границе:

- `csolve_core` **не** включает `json.hpp`, `plot.hpp`, `report*.hpp`,
  `console.hpp` (если используется интерфейс `RunLog`), `args.cpp`/`run.cpp`;
- `TableSource` становится реализацией `TableRepository` в `csolve_data`;
  сигнатуры `prepareRun`, `buildMixtureKernels`, `depolSetBuild`,
  `buildSpectra`, `profileFinalize` принимают `TableRepository&`/указатель на
  интерфейс;
- `Console&` в численных функциях заменяется на `RunLog&` (информация/
  предупреждения); `Console` реализует `RunLog` и остаётся в
  `csolve_support`/`csolve_app`; формат текста сохраняется;
- UI допускается включать только публичные заголовки `csolve_app` и
  `csolve_core` (модели результата/view-модели), но не `internal/*` и не
  `csolve_data`/`csolve_render` напрямую.

### 3.5. Единый поток данных

```mermaid
flowchart LR
    SRC1[CLI args/файлы] --> PARSE[Разбор входа\ncsolve_data: JSON/TXT\nCLI-флаги]
    SRC2[ImGui форма\nредакторы] --> WS
    SRC3[Vue JSON API] --> WS
    PARSE --> WS[WorkspaceState\ncsolve_app]
    WS --> VAL[Валидация и нормализация\n+ политики]
    VAL --> RC[RunController\nпоток, cancel, progress, log]
    RC --> CORE[csolve_core\ncomputeRun / computeBatch]
    CORE -->|Progress/Log через RunLog| RC
    CORE --> RES[RunResult / BatchResult]
    RES --> WS
    RES --> VM[ViewModels\ncsolve_app]
    VM --> GUIV[ImGui plot_views]
    VM --> WEBV[webui JSON serializer]
    RES --> EXP[ExportService\ncsolve_app]
    EXP --> DATA[csolve_data\nJSON/TXT/файлы]
    EXP --> REND[csolve_render\nSVG/docx/odt]
    RC -->|log/status snapshot| WS
```

Правила:

1. **Один вход.** Входные данные парсятся в доменные структуры на границе
   (`csolve_data`), а не внутри вычислительного цикла. GUI/Web передают в
   контроллер уже разобранные `MeasurementInput`/`BatchInput`; CLI парсит
   файл/текст тем же кодом. Временные файлы `csolve_*_batch.txt` исчезают.
2. **Одно состояние.** `WorkspaceState` содержит параметры, входные данные,
   флаги режима, пути, тексты редакторов, результат, лог/статус (или
   ссылку/снимок контроллера). `GuiSettings` и `web-state.json` становятся
   двумя представлениями одной схемы (см. 3.7), а не двумя ручными
   маппингами.
3. **Один контроллер.** `RunController` (преемник `gui::Job` + логики
   `Session::pollLoop`/`App::drainJob`) владеет фоновым потоком, токеном
   отмены, прогрессом, логом и завершением. UI только вызывает
   `startSingle/startBatch/cancel` и читает `snapshot()/takeLog()/poll()`.
4. **Один лог и прогресс.** Сообщения пишутся в единый буфер
   `{seq, level, text}`; `progress` монотонен внутри запуска; UI показывает
   статус/стадию через общие подписи. Отчёт получает текст лога из того же
   буфера (фильтрация по `warning` при необходимости).
5. **Один экспорт.** `ExportService` — единственное место, где решается, какие
   файлы, каталоги, предупреждения и `ReportFigure` получаются при экспорте
   JSON/графиков/отчёта/batch-отчёта. Функции возвращают структурированный
   `ExportOutcome { files, figures, warnings, log }`, а не печатают сами
   (печать/логирование — дело UI-адаптера). CLI и GUI/Web используют его
   одинаково.
6. **Одни view-модели.** `csolve_app::view` строит нейтральные data-структуры
   (ряды, подписи, единицы, маски, выборки кривых, сетки) из `RunResult`/
   `BatchResult`. ImGui-слой только рисует, web-слой только сериализует в JSON.
7. **Расчёт без побочных эффектов.** `computeRun`/`computeBatch` не пишут
   файлы, не строят графики/отчёты и не печатают пользовательский отчёт.
   Экспорт вызывается после получения результата через `ExportService`.
8. **Потокобезопасность.** Воркер ядра сообщает прогресс/лог через
   синхронизированные колбэки контроллера; UI-состояние защищено мьютексом
   (нужно для web/HTTP/WASM). Тяжёлый экспорт не должен выполняться под
   мьютексом состояния (см. риски, 8).

### 3.6. Модель представлений результата

Пример целевых view-моделей (нейтральные C++-структуры в `csolve_app`):

```cpp
namespace csolve::app::view {

struct DistributionView {
  std::vector<double> rGrid;          // как в Profile
  std::vector<double> meanLow, meanHigh;
  std::vector<double> mean, raw, vCum, truth;
  std::vector<std::vector<double>> bestCurves;  // уже с лимитом и маской
  int bestCount = 0;
};

struct CoefficientsView {
  std::vector<std::string> labels;
  std::vector<double> measured, fitted, residuals;
};

struct DiagnosticsView {
  std::vector<int> mList;
  std::vector<double> r0, r1;         // сетка окон
  std::vector<std::vector<double>> cond, norm; // [m][window]
};

struct EnsembleView { /* строки, выбранная кривая, выборка по узлам */ };
struct BatchSummaryView { /* серии err/V/... S(λ), δ_l(λ), доли сфер */ };
// ... аналогично для moments/depol/spectra/batchTable/batchAltitude
}
```

Переиспользование:

- `gui/plot_views.cpp`: `drawDistribution(const view::DistributionView&)`,
  `drawEnsemble(const view::EnsembleView&)` — только вызовы ImPlot;
- `webui/view_model.cpp`: `Json toJson(const view::DistributionView&)` —
  только сериализация;
- `csolve_render` (SVG) и batch-графики при желании тоже могут
  использовать эти же view-модели, чтобы подписи/единицы совпадали с UI.

Это убирает дублирование `toCm3`, `maskNonPositive`, `anyFinite`, подписей
каналов, `spectrumPanels`, `Geom`/basis-вычислений кривых ансамбля и
диагностических сеток.

### 3.7. Единая сериализация состояния

Предлагается одна каноническая схема `WorkspaceState` в JSON:

- поля `args` (все 70 параметров), `measurement`, `batch`, `flags`
  (`demo`, `batchMode`, `batchReport`, `batchReportOdt`), пути
  (`jsonPath`, `batchPath`, `outDir`, …), при необходимости UI-предпочтения
  в отдельной секции `ui`.
- Одна реализация `toJson/fromJson` в `csolve_app` (перенос
  `webui/state_json.cpp` как основы).
- `webui::Session::state()`/`patchArgs`/`setMeasurement`/`setBatch`/`setFlags`
  используют её напрямую.
- `gui/settings.cpp`: миграция на ту же схему (JSON-файл состояния) с
  сохранением чтения старого key=value для обратной совместимости; либо
  сохранение старого файла через общие функции полей. Решение о формате
  файла нужно подтвердить (см. раздел 10).
- `MeasurementInput` и `BatchInput` сериализуются одной реализацией, а не
  тремя.
- Опционально (фаза 4): таблица-дескриптор полей `Args` (имя, тип, ключ JSON,
  CLI-флаг, значение по умолчанию), из которой генерируются JSON-маппинг,
  key=value, `usageText`, метаданные формы. Это устраняет необходимость
  править 5–6 мест при добавлении поля.

> Важно: JSON web-API (`/api/state`, `/api/args`, `/api/measurement`,
> `/api/batch`, `/api/flags`) должен сохранить текущие ключи и семантику,
> чтобы Vue-клиент не пришлось переписывать. Единая схема должна быть
> совместимой надмножеством текущих ответов.

---

## 4. План реализации по фазам

### Фаза 0. Базовая линия и защитные механизмы

**Цель:** гарантировать, что рефакторинг не меняет поведение.

Задачи:

1. Зафиксировать исходное состояние (`master`/базовая ветка, версия
   инструментов, флаги CMake).
2. Прогнать и сохранить результаты:
   - `cmake -S . -B build -DCSOLVE_BUILD_TESTS=ON` и
     `ctest --test-dir build --output-on-failure`;
   - сборка GUI (`CSOLVE_BUILD_GUI=ON`), web/webview
     (`CSOLVE_BUILD_WEBUI/WEBVIEW=ON`), WASM (по `docs/wasm-bridge.md`);
   - `csolve-web --selftest`, `csolve-webview --selftest`,
     `csolve-gui --selftest`;
   - эталонные артефакты (во временный каталог вне репозитория): демо-запуск
     CLI (JSON, SVG, консольный текст, `.docx`/`.odt`), batch-запуск (весь
     каталог выходных файлов), ответы `/api/state` и `/api/result/*` для
     демо-режима, числа WASM.
3. Добавить (или подготовить) скрипт сравнения артефактов «до/после»
   (diff JSON/SVG/текста/имён файлов).
4. Зафиксировать обязательные инварианты в документации тестов:
   golden-текст отчёта, детерминизм `--jobs 1` vs `--jobs N`, формат JSON
   результата, коды/тела `/api/*`, формат batch-файлов.

**Критерий готовности:** все существующие тесты/селфтесты зелёные, эталоны
сохранены.

---

### Фаза 1. Общий прикладной слой `csolve_app` вместо `csolve_applib`/`gui`-зависимостей

**Цель:** один раз реализовать контроллер задачи, правила запуска/экспорта и
пути; убрать `webui → gui` и дублирование оркестрации. На этом этапе
`csolve_core` ещё не разделён (это фаза 2), поэтому не меняем алгоритмы и
форматы.

Задачи:

1. **Каталог/цель `csolve_app`** (можно переименовать `applib` в `app` или
   оставить имя цели `csolve_applib` как алиас на время):
   - перенести `gui/job.{hpp,cpp}` → `app/run_controller.{hpp,cpp}`,
     namespace `csolve::app` (временно сохранить `using Job = RunController`
     или обновить все вызовы);
   - перенести `applib/tasks.*` → `app/tasks.*` (политики);
   - вынести из `gui/settings.cpp` платформенную часть `configDir()`,
     `settingsPath()`, `readTextFile/writeTextFile` в `app/platform_paths.*`
     (общий код для GUI/web/WASM); `imguiIniPath` и GUI-настройки остаются в
     `gui`;
   - убрать `gui` из `PUBLIC` include-каталогов `csolve_app`; webui должен
     включать только `app/*` и публичные заголовки ядра.
2. **`RunController`** — единый преемник `gui::Job` и логики опроса:
   - состояния: `Idle → Running → (Finished | Cancelled | Error)`;
   - API: `startSingle(RunRequest)`, `startBatch(BatchRequest | Args + batch
     source)`, `cancel()`, `poll()`/`joinIfDone()`, `snapshot()` (progress,
     status, error, running), `takeLog(since)`/`logSince(seq)`,
     `result()`/`takeResult()`;
   - единый лог `{seq, text, warning}` с ограничением истории (как 5000);
   - `monotonicProgress` и мьютексы внутри контроллера;
   - обработка `RunCancelled` и `std::exception` в одном месте;
   - поддержка синхронного режима/ожидания для CLI (не обязателен отдельный
     код запуска).
3. **Единые политики запуска** (`app/policy.*`):
   - `validateAndNormalize(Args&, Flags, warnings)` с зафиксированным порядком
     (выбрать и задокументировать один порядок; проверить различия GUI/web);
   - `prepareBatchRequest(...)` (форсирование SVG, `batchOutDir`, отчёт);
   - `prepareSingleRequest(...)`;
   - `autoSaveSingle(...)`, автосохранение batch-отчёта — единая реализация
     (сейчас частично в `tasks.cpp`, частично в `App`/`Session`);
   - `stageName(Stage)` и подписи стадий — в одном месте.
4. **`ExportService`** (`app/export_service.*`):
   - `exportJson`, `exportPlots`, `exportReport`, `exportBatchReport`,
     `autoSaveSingle`, `writeBatchReport`;
   - единая обработка `outDir`, относительных путей, создания родительских
     каталогов, переиспользования `ReportFigure` (логика из
     `exportReportResult`/`Session::exportReport`);
   - возвращают `ExportOutcome`/`ReportFigure` + предупреждения/лог; не
     печатают напрямую;
   - убрать прямые вызовы `csolve::writeJsonResult`/`exportPlots`/
     `exportReport` из `gui/app_actions.cpp` и `webui/session.cpp`.
5. **Адаптация UI:**
   - `gui/App`: заменить `Job`/`jobDrained_`/самописный drain/log на
     `RunController` и политики; `App` хранит только GUI-предпочтения и
     отображает снимки;
   - `webui::Session`: заменить `job_`/`pollLoop`/`finish*Locked`/экспортные
     методы на `RunController` + `ExportService`; при необходимости оставить
     фоновый тик, который вызывает `controller.poll()` и копирует снимок/лог
     в JSON-состояние (или использовать колбэк/condition_variable);
   - `webui/session.hpp` больше не включает `gui/job.hpp`;
   - `webui/session.cpp` больше не включает `gui/settings.hpp`;
   - `stageName` удалить из одного из файлов.
6. **Тесты:** обновить include-пути; добавить `test_run_controller.cpp`
   (запуск/успех/ошибка/отмена, монотонность прогресса, последовательность
   лога, повторный запуск) и `test_policy`/`test_export_service`.

**Критерий готовности:**

- `webui` не зависит от каталога/заголовков `gui/` (проверяется grep/скриптом);
- в `gui/app_actions.cpp`, `webui/session.cpp`, `applib/tasks.cpp` остались
  только адаптеры (нет дублирующих реализаций валидации/экспорта/путей);
- все тесты/селфтесты зелёные; артефакты демо-прогонов совпадают с фазой 0.

---

### Фаза 2. Разделение `csolve_core` на `core / data / render`

**Цель:** получить настоящее вычислительное ядро без файлового I/O, рендеринга,
отчётов и CLI; вынести I/O/рендеринг в отдельные статические библиотеки.

Задачи:

1. **Интерфейсы в ядре (`csolve_support`/`csolve_core`):**
   - `RunLog` (info/warn; возможно, `format`-подобные хелперы или простые
     `std::string`): заменить `Console&` в сигнатурах численных функций
     (`inverse`, `profile`, `depol`, `spectra`, `mixture`, `prepare`,
     `batch_*`) на `RunLog&`; `Console` реализует этот интерфейс.
   - `TableRepository` (абстрактный доступ: `collectAvailable`, `get`,
     `label`, `describe`, `isEmbedded`, признаки смеси/качества и т.д. — по
     фактическим вызовам `TableSource` в `prepare`, `mixture`, `depol`,
     `profile`, `spectra`): заменить `TableSource&`/`shared_ptr<TableSource>`
     на интерфейс; реализация `FileTableRepository`/`EmbeddedTableRepository`
     — в `csolve_data`.
   - Вынести модель таблиц/каналов (`Table`, `Channel`, `Channels`,
     `ParsedTable`/`KTable`) в ядро; парсинг и каталог — в `csolve_data`.
   - Временно оставить `Args` как модель опций в общем слое; убрать из
     `core` реализацию `parseArgs`/`usageText` (перенести в CLI/app).
2. **Создать `csolve_data`:**
   - перенести парсинг/каталог/кэш из `src/tables.cpp`;
   - `src/embedded.cpp` и сгенерированный `embedded_bases.cpp`;
   - JSON I/O из `src/json.cpp` (оставив в ядре/модели только
     `MeasurementInput` и типы результата; запись результата — в `data`);
   - `src/batch_io.cpp` (TXT-разбор/сериализация);
   - табличные писатели из `src/batch_output.cpp` (форматирование
     `dist_*.txt`, `spectrum_*.txt`, `moments.txt`, …);
   - определить compile definitions `CSOLVE_NO_EMBEDDED_TABLES` и генерацию
     embedded-исходника на этой цели;
   - единый `Json`/`JsonValue` (например, вынести `webui::Json` или общий
     класс в `csolve_support`/) — как минимум для `data`, как максимум для
     webui (фаза 3).
3. **Создать `csolve_render`:**
   - перенести `src/plot.cpp`, `src/plot_internal.cpp`, подключение
     `third_party/signalsmith-plot` (SYSTEM PRIVATE) → `csolve_render`;
   - перенести `src/report.cpp` (консольный текст) и `src/report_doc.cpp`
     (`.docx/.odt`), `appliedOptionLines`;
   - `csolve_render` зависит от `csolve_support`/`csolve_core`, но не от
     `app` и UI.
4. **Разделить оркестрацию расчёта и вывода:**
   - `src/service.cpp`:
     - оставить в `csolve_core` чистый `computeRun`, принимающий
       `RunRequest` (с `TableRepository`/подготовленными данными) и `RunLog`;
     - убрать из `computeRun` вызовы `reportSummary/reportMoments/
       reportDepolarization/reportModes/reportCondition` и `singleReportDoc`;
       вариант сохранения порядка текста: интерфейс `RunReporter` /
       колбэк, реализуемый в `csolve_app`/`render`, либо вызов отчёта сразу
       после `computeRun` в приложении с сохранением порядка и контракта
       `Stage::Done` (проверить `tests/test_service.cpp` и golden-тесты);
     - `exportJson/exportPlots/exportReport` перенести в `csolve_app`
       (`ExportService`).
   - `src/batch.cpp`:
     - выделить `computeBatch(const BatchRequest&, RunLog&, cancel,
       progress)` в `csolve_core`: только расчёт профилей по высотам,
       метрик и структур результата; **без** `fs::create_directories`,
       записи `dist_*`, графиков и `writeReportDoc`;
     - `BatchResult` очистить от `std::optional<ReportDoc> report`
       (`src/batch.hpp:84`); отчёт строится в `csolve_render`/
       `csolve_app` из `BatchResult` + лога при экспорте;
     - `src/batch_output.cpp`: разделить на чистые вычислители/форматтеры
       (данные) и `ExportService`-оркестрацию (запись файлов, графики,
       отчёт); `emitProfile` разделить на вычисление профиля/метрик и
       запись выходов;
     - старую `runBatch` оставить как совместимую обёртку на время миграции
       (или сразу перевести вызовы CLI/GUI/Web/тестов на новую схему).
   - `computeRun`: убрать зависимость `RunRequest` от пути к файлу данных
     (вход уже `MeasurementInput`); `args.data` остаётся только для
     отображения/лога/metadata.
5. **Перенести CLI из ядра:**
   - `src/args.cpp` (`parseArgs`, `usageText`, `validateArgs`) и
     `src/run.cpp`/`run.hpp` → CLI-адаптер (например,
     `cli/main.cpp`, `cli/run.cpp`, `cli/args.cpp`);
   - `src/main.cpp` остаётся тонкой точкой входа и линкует `csolve_app`;
   - перенести `CSOLVE_VERSION` на цель CLI/app (или генерировать
     `version.hpp`), т.к. сейчас define `PRIVATE` на `csolve_core`
     (`CMakeLists.txt:185`) и используется в `run.cpp`;
   - `validateArgs`/нормализацию сделать общими в `csolve_app`; CLI вызывает
     их, а не содержит собственный блок форсирования SVG.
6. **CMake и тесты:**
   - переписать `CMakeLists.txt`: цели `csolve_support` (если выделяется),
     `csolve_core`, `csolve_data`, `csolve_render`, `csolve_app`;
   - для `csolve_core` использовать только публичные include-каталоги
     (см. фазу 4), внутренние заголовки — `PRIVATE`, либо пока оставить
     единый каталог с контролем через скрипт слоёв;
   - `csolve_tests` линкует `csolve_app` + при необходимости `core/data/
     render` (unit-тесты могут включать внутренние заголовки — разрешить
     отдельно);
   - обновить `tools/wasm-spike` (если собирается как отдельная цель) и
     `tools/embed_tables.cpp` (использует только свои типы).
   - Проверить `csolve-wasm`: линковать `csolve_app`/`webui_core` и только
     необходимые слои; сохранить флаги Emscripten и `NODERAWFS` для
     генератора таблиц.

**Критерий готовности:**

- `csolve_core` не содержит `#include <filesystem>/<fstream>`, `plot`,
  `report`, `report_doc`, `json`-парсеров, `args.cpp`/`run.cpp`, не ссылается
  на `csolve_data`/`csolve_render`/`app`/UI;
- `computeRun`/`computeBatch` не пишут файлы и не строят графики/отчёты
  (проверяется тестом/обзором);
- CLI, GUI (сборка), web (selftest), WASM (сборка + числа) работают;
- golden-тесты отчёта, JSON-результата, batch-файлов и `--jobs 1/N`
  проходят без изменений.

---

### Фаза 3. Унификация состояния, сериализации, логов и view-моделей

**Цель:** выполнить пункт 3 задания: единые потоки данных для всех UI.

Задачи:

1. **`WorkspaceState` в `csolve_app`:**
   - сформировать структуру из полей, которые сейчас дублируются в
     `gui::App` и `webui::Session`: `Args`, `MeasurementInput`, `BatchInput`,
     флаги (`demo`, `batchMode`, `batchReport`, `batchReportOdt`), пути
     (`jsonPath`, `batchPath`, тексты редакторов, `outDir`), результат
     (`optional<RunResult>`, `optional<BatchResult>`, `lastSingleFigures`),
     статус/ошибка;
   - явно отделить UI-предпочтения (вкладка, `logY`, `showBest`, выбранный
     индекс) — они остаются локальными для GUI/Web или в секции `ui`;
   - предоставить потокобезопасный доступ (mutex) для web/WASM; GUI может
     использовать те же методы без блокировок там, где один поток.
2. **Единая сериализация:**
   - перенести `webui/state_json.cpp` (или его ядро) в `csolve_app` как
     `workspace_json.*`: одна реализация `argsToJson/applyArgs`,
     `measurementToJson/FromJson`, `batchToJson/FromJson`, flags/paths;
   - `webui::Session` использует её; `webui/state_json.*` становится тонким
     адаптером/удаляется;
   - `gui/settings.cpp` использует её для сохранения/загрузки состояния (с
     поддержкой чтения старого key=value либо решением о миграции формата);
   - `GuiSettings`/`web-state.json` совместимы по ключам для Vue API;
   - объединить JSON-типы: один парсер/сериализатор для `csolve_data` и
     `webui` (или явный адаптер с тестами эквивалентности); сохранить
     `jnum`-форматирование NaN/Inf (`null`) и тексты ошибок парсинга.
3. **Единые view-модели:**
   - реализовать `csolve_app::view` builders для всех текущих экранов:
     distribution, coefficients, moments, depol, spectra, ensemble/curve,
     diagnostics models/grid, batch table/summary/altitude;
   - перенести туда вычисления из `gui/plot_views.cpp` и
     `webui/view_model.cpp` (единицы, маскирование, подписи, выбор
     кривых/лимитов, `spectrumPanels`, `Geom`/basis-оценки, сводные
     серии batch);
   - `gui/plot_views.cpp` рисует только по view-моделям;
   - `webui/view_model.cpp` только сериализует view-модели; JSON-ключи и
     структуры ответов сохранить (эталонные тесты/selftest);
   - при желании использовать view-модели в SVG-рендерере/отчётах для
     согласованности подписей и единиц.
4. **Единый лог/статус/прогресс:**
   - контроллер становится единственным владельцем лога
     `{seq, text, warning}` и статуса; `App`/`Session` удаляют собственные
     `log_`/`appendLogLocked`/`consoleLogTextLocked` или оставляют только
     отображение/окно;
   - `Session::log(since)` и GUI-панель читают из контроллера; снимок лога
     для отчёта (`logText`/`warnText`) строится общим методом;
   - статусные сообщения/ошибки/отмена формируются в контроллере, UI только
     отображает;
   - `stageName` и форматирование стадий — общий модуль.
5. **Batch без временных файлов:**
   - GUI/Web передают `BatchInput` (или явный источник `Path | InMemory`)
     в `RunController`/`computeBatch`, без записи `csolve_*_batch.txt`;
   - `args.batch` сохраняется только как отображаемое имя источника/путь для
     сообщений; либо `computeBatch` принимает `BatchSource` с меткой;
   - CLI читает файл через `csolve_data` и передаёт `BatchInput` тем же
     путём.
6. **Экспорт без удержания блокировок / дублирования:**
   - все экспортные операции — через `ExportService` (из фазы 1);
   - в `Session` не выполнять файловый экспорт/автосохранение под `mu_`
     (сделать снимок результата/лога под мьютексом, затем экспортировать вне
     него или в рабочем потоке контроллера); аналогично для GUI при
     необходимости — не блокировать кадр тяжёлыми операциями;
   - единые правила: `outDir` + относительный путь, создание родительских
     каталогов, формат SVG, предупреждения, список файлов (`files` для
     WASM/браузера).
7. **CLI-адаптер на общем слое:**
   - `run.cpp` использует `csolve_app` для нормализации/политик/экспорта,
     убирая собственный дубль SVG-форсирования;
   - сохранить точный текст справки/предупреждений/ошибок и коды возврата
     (обновить тесты, если тексты сознательно унифицируются; по умолчанию —
     не менять).
8. **Тесты:**
   - `test_workspace_json` (round-trip всех полей, совместимость форматов,
     миграция настроек);
   - `test_view_models` (сверка с текущими вычислениями ImGui/Plotly на
     фикстурах, единицы/маскирование/лимиты);
   - `test_log_and_controller` (seq/порядок/лимит, текст для отчёта);
   - API-снимки `/api/state`/`/api/result/*` до/после; WASM-числа;
   - тест «нет временных batch-файлов» (или отсутствие записи при
     in-memory запуске).

**Критерий готовности:**

- в репозитории одна реализация маппинга `Args`/`MeasurementInput`/
  `BatchInput` и одна реализация экспорта;
- `gui/plot_views.cpp` и `webui/view_model.cpp` не содержат дублирующейся
  вычислительной/форматной логики представлений (только рендер/сериализация);
- нет временных файлов для batch в GUI/Web;
- все тесты/селфтесты/эталоны совпадают; web-API и JSON результата не
  изменились.

---

### Фаза 4. Опциональная структурная доводка

Не обязательна для достижения трёх пунктов задания, но полезна для
долгосрочной поддерживаемости:

1. **Физическое разделение заголовков/каталогов и публичные API:**
   - перенести публичные заголовки в `include/csolve/{core,data,render,app}`,
     внутренние — в `internal/`/`src/`;
   - сделать include-каталоги `PRIVATE` для внутренних заголовков, чтобы
     нарушение слоёв ловилось компилятором;
   - добавить CI-тест/скрипт проверки графа включений и зависимостей CMake
     (см. 6.3).
2. **Декомпозиция `Args`/`RunOptions`:**
   - разделить на группы: `SolverOptions`, `TableOptions`,
     `OutputOptions`, `PlotOptions`, `BatchOptions`, `SpectrumOptions`,
     `DepolOptions`, `MixtureOptions`, `DemoOptions`, `JobOptions`, плюс
     CLI-флаги;
   - ядро использует только расчётные группы; приложение/рендер — выходные;
     миграционные аксессоры/alias на время перехода;
   - после стабилизации — дескрипторы полей (схема), генерирующие JSON/
     key=value/usage/метаданные формы.
3. **Память и результат:**
   - оценить необходимость хранения полного `Design` в `RunResult` (сейчас
     он нужен только для диагностики `cond`/`||A||`); можно вычислять
     `DiagnosticsView`/сводку до сохранения результата и опционально
     освобождать тяжёлые матрицы;
   - batch хранит полные `Profile` для всех высот; при необходимости — ленивые
     проекции/выборка, но только после замеров и с сохранением API.
4. **Документация:** обновить `docs/ARCHITECTURE.md` (целевая диаграмма
   слоёв), `README.md` (состав целей/сборка), `CHANGELOG.md`, при
   необходимости — `docs/wasm-bridge.md`.

---

## 5. Карта переноса файлов

| Текущий файл/каталог | Куда | Примечание |
|---|---|---|
| `src/types.hpp`, `src/common.*`, `src/progress.hpp`, `src/parallel.hpp` | `csolve_support` (или публичная база `csolve_core`) | общие типы/прогресс/параллелизм |
| `src/console.*` | `csolve_support` (реализация `RunLog`) | текстовый вывод/захват для отчёта; ядро использует интерфейс |
| `src/spline.*`, `src/linalg.*`, `src/basis.*`, `src/monotone.*`, `src/smoothing.*`, `src/stats.*` | `csolve_core` | численные методы |
| `src/kernels.*`, `src/design.*`, `src/inverse.*`, `src/ensemble.*` | `csolve_core` | доменная математика |
| `src/depol.*`, `src/spectra.*`, `src/mixture.*`, `src/profile.*`, `src/prepare.*` | `csolve_core` | после замены `Console`→`RunLog`, `TableSource`→`TableRepository` |
| `src/tables.*` | разделить: модель/`KTable`/`Channel` → `csolve_core`; парсинг/каталог/`TableSource` → `csolve_data` | интерфейс `TableRepository` |
| `src/embedded.*` + `${CSOLVE_EMBED_SRC}` | `csolve_data` | определения `CSOLVE_NO_EMBEDDED_TABLES` перенести сюда |
| `src/json.*` | модель `MeasurementInput` → `csolve_core`/модель; парсер/писатель, `writeJsonResult` → `csolve_data` | один JSON-тип |
| `src/batch.hpp` | модель `BatchInput`/`BatchResult` → `csolve_core`; запрос/сервис → `csolve_app` | удалить `optional<ReportDoc>` из `BatchResult` |
| `src/batch.cpp` | `computeBatch` → `csolve_core`; `runBatch`-оркестрация/экспорт → `csolve_app` | расчёт без файлов/графиков/отчётов |
| `src/batch_io.cpp` | `csolve_data` | TXT-разбор/сериализация |
| `src/batch_thin.cpp`, `src/batch_lidar.cpp` | алгоритмы → `csolve_core` (с `RunLog`/`Args`-моделью); при наличии I/O — `csolve_app`/`data` | проверить после чистки зависимостей |
| `src/batch_output.cpp` | форматтеры/писатели таблиц → `csolve_data`; оркестрация записи/графиков/отчёта → `csolve_app`/`ExportService` | `emitProfile` разделить на расчёт/запись |
| `src/plot.*`, `src/plot_internal.*`, `third_party/signalsmith-plot` | `csolve_render` | include third_party SYSTEM PRIVATE |
| `src/report.*`, `src/report_doc.*` | `csolve_render` | golden-текст сохранить |
| `src/service.cpp` | `computeRun` + `RunRequest`/`RunResult` → `csolve_core`; `export*`/`singleReportDoc` → `csolve_app`/`render` | убрать отчёт/экспорт из `computeRun` |
| `src/args.*` | модель `Args`/`RunOptions` + общая валидация/нормализация → `csolve_app`/модель; `parseArgs`/`usageText` → `csolve_cli` | CLI-парсер не в ядре |
| `src/run.*`, `src/main.cpp` | CLI-адаптер (`csolve_cli`) | `main` линкует `csolve_app` |
| `gui/job.*` | `csolve_app` (`RunController`) | namespace `csolve::app` |
| `gui/settings.*` | платформенные пути/атомарная запись → `csolve_app`; `GuiSettings`/`imguiIniPath` → `gui`; сериализация → `csolve_app` (`workspace_json`) | чтение старого формата сохранить |
| `applib/tasks.*` | `csolve_app` (`policy`/`export_service`) | один код для CLI/GUI/Web |
| `gui/app*`, `gui/plot_views.*` | `csolve_gui_lib` | только UI: формы, рендер view-моделей |
| `gui/process_memory.hpp`, `gui/worker_thread.hpp` | `worker_thread` → `csolve_app`; `process_memory` — GUI/опционально app | мониторинг памяти — UI-индикатор |
| `webui/session.*` | `csolve_webui_core` как JSON-адаптер над `csolve_app` | убрать `job_of_gui`/`settings`/свой state |
| `webui/state_json.*` | `csolve_app` (`workspace_json`) | один маппинг полей |
| `webui/view_model.*` | `csolve_webui_core` (только сериализация `csolve_app::view`) | вычисления — в `csolve_app` |
| `webui/json_value.hpp` | общий `Json` в `csolve_support`/`data` (или адаптер) | согласовать обработку NaN/ошибок |
| `webui/api_dispatch.*`, `server.*`, `launcher.*`, `selftest.*`, `wasm_api.cpp`, `webview_*` | остаются в `webui` | транспортные адаптеры не меняются по смыслу |
| `tests/*` | обновить include/link; добавить тесты слоёв/контроллера/сериализации/view-моделей | unit-тестам разрешить внутренние заголовки |

---

## 6. Изменения CMake и CI

### 6.1. Схема целей (эскиз)

```cmake
add_library(csolve_support STATIC src/types.cpp ...)   # или INTERFACE, если header-only
target_link_libraries(csolve_support PUBLIC Eigen3::Eigen Threads::Threads)
target_link_libraries(csolve_support PRIVATE csolve_warnings)
target_precompile_headers(csolve_support PRIVATE "${CSOLVE_PCH_HEADER}")

add_library(csolve_core STATIC
  # численные и доменные файлы, computeRun/computeBatch
)
target_link_libraries(csolve_core PUBLIC csolve_support)
target_include_directories(csolve_core PUBLIC  # только публичные заголовки
  "${CMAKE_CURRENT_SOURCE_DIR}/include/csolve/core")
target_include_directories(csolve_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
target_link_libraries(csolve_core PRIVATE csolve_warnings)

add_library(csolve_data STATIC
  # tables loader, embedded+generated, json_io, batch_io, text writers
)
target_link_libraries(csolve_data PUBLIC csolve_core csolve_support)
target_link_libraries(csolve_data PRIVATE csolve_warnings)

add_library(csolve_render STATIC
  # plot, plot_internal, report, report_doc
)
target_include_directories(csolve_render SYSTEM PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
target_link_libraries(csolve_render PUBLIC csolve_core csolve_support)
target_link_libraries(csolve_render PRIVATE csolve_warnings)

add_library(csolve_app STATIC
  # workspace, serialization, run_controller, policy, export_service, view_models
)
target_link_libraries(csolve_app PUBLIC
  csolve_core csolve_data csolve_render csolve_support)
target_link_libraries(csolve_app PRIVATE csolve_warnings)
```

> В переходный период (фазы 1–2) можно оставить старые имена/алиасы
> (`add_library(csolve_applib ALIAS csolve_app)`), чтобы не ломать CMake
> потребителей/CI; после миграции — удалить.

### 6.2. Compile definitions и параметры

- `CSOLVE_VERSION`: сейчас `PRIVATE` на `csolve_core` (`CMakeLists.txt:185`).
  Вынести в `csolve_support`/CLI (например, сгенерированный
  `csolve/version.hpp` или `PRIVATE` на целях, где используется `run.cpp`);
  не тащить в `data/render`.
- `CSOLVE_NO_EMBEDDED_TABLES`/генерация `embedded_bases.cpp`: только
  `csolve_data` (и `tool/embed_tables`), не `core`.
- `CSOLVE_EMBED_BASES` — опция верхнего уровня; изменение поведения
  генерации не трогать; проверить обе конфигурации (`ON`/`OFF`).
- `CSOLVE_UNITY_BUILD` — оставить для `csolve_core` (и, возможно, `data`) с
  учётом коллизий внутренних символов; тесты не включать.
- Emscripten: общие `-pthread -fexceptions` остаются на уровне всего проекта
  (как сейчас), `NODERAWFS` для `csolve_embed_gen` не менять.
- PCH: новый общий `pch.hpp` для `core`/`data`/`render`/`app`; GUI/Web —
  свои, как сейчас.

### 6.3. Автоматическая проверка слоёв

Добавить в CI/ctest скрипт (Python/CMake) с правилами:

| Источник | Запрещённые зависимости/включения |
|---|---|
| `core` | `data`, `render`, `app`, `gui`, `webui`; `<filesystem>`, `<fstream>`, `plot.hpp`, `report*.hpp`, `json.hpp` |
| `data` | `render`, `app`, `gui`, `webui` |
| `render` | `app`, `gui`, `webui` |
| `app` | `gui`, `webui`, ImGui/ImPlot/httplib/webview |
| `gui` | `webui`, внутренние заголовки `core`/`data`/`render` (только публичный `app` API) |
| `webui` | `gui` (каталог/заголовки), внутренние заголовки `core`/`data`/`render` |

Скрипт разбирает `#include "..."` по каталогам и/или проверяет
`target_link_libraries`/include-каталоги в CMake-модели. Запускать в CI
(например, `tests/test_architecture` или отдельный шаг workflow).

### 6.4. CI-матрица

- Linux/macOS/Windows, Release/Debug (как сейчас в `.github/workflows/`).
- Варианты CMake:
  - по умолчанию (CLI + tests);
  - `-DCSOLVE_BUILD_GUI=ON`;
  - `-DCSOLVE_BUILD_WEBUI=ON -DCSOLVE_BUILD_WEBVIEW=ON`;
  - `-DCSOLVE_BUILD_WASM=ON` (Emscripten, по `docs/wasm-bridge.md`);
  - `-DCSOLVE_EMBED_BASES=OFF` (внешние таблицы/`CSOLVE_NO_EMBEDDED_TABLES`)
    — проверить, что `csolve_data` корректно собирается без blob.
- Быстрые smoke-проверки: `ctest`, selftests `csolve-web`/`csolve-webview`/
  `csolve-gui`, Playwright WASM (как в workflow).

---

## 7. Тестирование и критерии приёмки

### 7.1. Инварианты поведения (проверять на каждом этапе)

1. **CLI:** справка, коды возврата, текст ошибок, консольный отчёт и
   предупреждения соответствуют базовой линии (с учётом golden-тестов).
2. **JSON результата:** ключи, форматирование чисел (`jnum`), структура
   совпадают байт-в-байт на эталонных прогонах (кроме намеренных
   расширений, которых быть не должно).
3. **Batch:** имена и содержимое `dist_*.txt`, `spectrum_*.txt`,
   `moments.txt`, `refractive.txt`, `errors.txt`, `delpol.txt`,
   `lidar_ratios.txt`, `sphere_fraction.txt`, графики и `.docx/.odt` —
   эквивалентны эталону; поведение `--no-plot`/`--report` сохраняется.
4. **Web API:** `GET /api/state`, `/api/result/*`, `/api/batch/*`,
   `/api/export/*`, `/api/status`, `/api/log` — те же коды/JSON-схемы;
   Vue-клиент не меняется.
5. **WASM:** демо-прогон через мост даёт те же числа (`reff`, `volConc`, `N`,
   `mRe`, `mIm`), персист `web-state.json` работает; `/api/healthz`.
6. **GUI:** `--selftest` проходит; формы/вкладки отображают те же данные;
   автосохранение/экспорт работают.
7. **Детерминизм:** `--jobs 1` и `--jobs N` дают идентичный JSON/вывод.
8. **Отмена/ошибки/прогресс:** `RunCancelled` и ошибки не зависают, прогресс
   монотонен и доходит до 1.0, лог не теряет строки при переполнении.

### 7.2. Новые тесты, которые нужно добавить

- `test_architecture` / `check_layering.py` — запрещённые зависимости и
  включения.
- `test_run_controller` — жизненный цикл single/batch, успех/ошибка/отмена,
  повторный запуск, потокобезопасность чтения статуса/лога/прогресса.
- `test_workspace_json` — round-trip всех полей `Args`, `MeasurementInput`,
  `BatchInput`, flags/paths; совместимость со старым форматом настроек и
  текущими ключами web-API; проверка, что все поля, реально используемые в
  ядре, сериализуются.
- `test_export_service` — все виды экспорта во временный каталог, относительные
  пути/`outDir`, создание каталогов, возврат `files/figures/warnings`, повторное
  использование графиков отчётом.
- `test_view_models` — эталонные значения (единицы, маскирование, лимиты,
  подписи) для single/batch/diagnostics; проверка, что вычислительная часть
  находится только в билдере, а GUI/Web не дублируют её.
- `test_policy` — порядок валидации/нормализации, смеси + внешние таблицы,
  форсирование SVG, batch-настройки, единые предупреждения.
- Снимки API-ответов (JSON golden) для small demo run (можно совместить с
  существующим `webui/selftest.cpp`).
- Тест отсутствия записи временных файлов при in-memory batch-запуске.

### 7.3. Проверка производительности и размера

- Замер времени сборки (clean build) и размера бинарников CLI/GUI/WASM до и
  после; ожидается отсутствие существенного ухудшения, для WASM — возможно
  уменьшение за счёт разделения слоёв, если часть не линкуется.
- Замер времени демо- и batch-прогона: алгоритмы не меняются, допуск —
  несколько процентов на измерительные шумы.
- Проверить, что переразбиение библиотек не ломает PCH/unity и не приводит к
  дублированию кода в нескольких DSO (статическая линковка в один бинарник
  каждого UI).

### 7.4. Критерии приёмки по заданию

- [ ] `csolve_core` — отдельная статическая библиотека, содержащая только
      вычислительное ядро (без файлового I/O, рендеринга, отчётов, CLI/UI) и
      не зависящая от верхних слоёв.
- [ ] Все UI-интерфейсы (CLI, ImGui, web, WebView, WASM) используют один и
      тот же прикладной API/ядро; в их коде нет собственных реализаций
      валидации/оркестрации/экспорта/вычислений представлений.
- [ ] Потоки данных унифицированы: одна модель состояния/сериализации, один
      контроллер запуска, один лог/прогресс, один `ExportService`, одни
      view-модели; batch передаётся в память без временных файлов.
- [ ] Все существующие и новые тесты/селфтесты/эталоны проходят; поведение
      и форматы сохранены.
- [ ] Границы слоёв автоматически проверяются в CI; документация обновлена.

---

## 8. Риски и меры снижения

| Риск | Проявление | Мера |
|---|---|---|
| Циклические зависимости при распиле `tables`/`Console`/`Args` | `prepare`/`mixture`/`depol`/`spectra`/`profile` зависят от `TableSource`, `Console`, `Args` | Сначала ввести интерфейсы `TableRepository`/`RunLog` и оставить тонкие обёртки; `Args` временно оставить общей моделью; двигаться небольшими коммитами с проходящими тестами. |
| Изменение поведения из-за разного порядка валидации/нормализации | GUI vs Web дают разные ошибки/предупреждения | Зафиксировать единый порядок политики, покрыть `test_policy`, сравнить эталоны ошибок. |
| Расхождение текста отчёта/логов | Golden-тесты `test_report_text`, CLI-вывод | Не менять сообщения/форматирование; использовать `RunLog`-адаптер, сохраняющий текст; проверять diff. |
| Несовпадение JSON web-API | Vue-клиент/тесты/selftest | Каноническая схема как надмножество текущих ключей; снимки `/api/*` до/после; менять ключи только осознанно. |
| Разные JSON-типы (JValue vs webui::Json) | Разное поведение ошибок/NaN/экранирования | Объединять после стабилизации слоёв; тесты парсинга/сериализации; сохранить `jnum` и `null` для NaN. |
| Блокировки/гонки в web/HTTP/WASM | Экспорт под `mu_`, `pollLoop`, потоки Emscripten | Не делать тяжёлый I/O под мьютексом; снимок состояния под lock → экспорт вне; сохранить пул pthread/флаги WASM; stress/selftest. |
| Потеря/дублирование логов при смене владельца | `Job::takeLog` + `Session` pollLoop + UI deque | Единый лог в контроллере с `seq`; атомарное чтение `since`; тесты на переполнение/порядок. |
| Ошибки при удалении `ReportDoc` из `BatchResult` | `writeBatchReport`, `App`/`Session`, тесты | Собрать отчёт в `ExportService`/`render` из `BatchResult` + лога; обновить тесты `test_service`/`test_report`. |
| Проблемы сборки/упаковки из-за новых целей | Windows DLL/импорт, macOS bundle, Emscripten | Явные `STATIC`; проверить все конфигурации CI; сохранить compile definitions на нужных целях; не менять флаги упаковки. |
| Рост объёма кода/времени из-за `Args`-схемы | Слишком большая механическая правка | Вынести схему в фазу 4 как опциональную; сначала одна ручная реализация `workspace_json` в `csolve_app` (уже сокращает 3 копии до 1). |
| Память/размер результата | `Design`/профили batch в памяти | Фиксировать базовые замеры; оптимизации (вью-сводки/ленивые данные) — только после функционального рефакторинга и замеров, не смешивать с ним. |

---

## 9. Оценка и порядок работ

Оценки ориентировочные (один разработчик, включая тесты и проверку сборок):

| Фаза | Работы | Оценка |
|---|---|---|
| 0 | baseline, эталоны, скрипт diff | 1–2 дня |
| 1 | `csolve_app`: `RunController`, policy, `ExportService`, пути; перевод GUI/Web; удаление `webui→gui` | 4–6 дней |
| 2 | `core/data/render`: интерфейсы `TableRepository`/`RunLog`, перенос I/O/рендера/CLI, чистый `computeRun/computeBatch`, CMake/тесты | 6–9 дней |
| 3 | `WorkspaceState`/сериализация, единые view-модели, лог/статус, batch без temp-файлов, экспорт без lock, CLI на общем слое | 6–8 дней |
| 4 | опционально: физические include-пути, `Args`-группы/схема, память, документация | 4–8 дней |

Рекомендуемый порядок: `0 → 1 → 2 → 3 → (4)`. Фазы 1 и 2 частично можно
вести параллельно, если разделить зоны ответственности (фаза 1 в основном
`app`/`gui`/`webui`, фаза 2 — `src/*`/`CMakeLists`), но для минимизации
конфликтов в CMake и заголовках последовательный порядок предпочтительнее.
После каждой фазы — отдельная ветка/PR с зелёными тестами и сравнением
эталонов; откат на предыдущую фазу возможен без смешения изменений.

---

## 10. Решения, которые стоит подтвердить перед реализацией

1. **Формат хранения настроек GUI.** Переводить `gui/settings.cpp` на JSON
   `workspace` (с чтением старого key=value) или оставить файл key=value, но
   генерировать его из общей схемы? Первый вариант чище, второй — меньше
   изменений на диске у пользователей.
2. **Объединение JSON-типов.** Делать один `Json` для `data` и `webui` сразу
   или оставить два типа с адаптером? Влияет на объём фазы 3.
3. **Судьба `Args`.** Оставить один struct как «модель опций» (быстрее и
   безопаснее) или сразу разделить на `RunOptions`/`OutputOptions`/… (чище,
   но больше механических правок)?
4. **`BatchResult::report`.** Удалять `optional<ReportDoc>` сразу в фазе 2
   (меняет API `writeBatchReport` и тесты) или временно оставить как
   совместимое поле, заполняемое `ExportService`? Рекомендуется удалить и
   обновить вызовы.
5. **Асинхронность экспорта.** Нужно ли выносить экспорт в отдельный
   рабочий поток контроллера для web/GUI (сложнее, но не блокирует UI/HTTP),
   или достаточно снять мьютекс на время экспорта (проще)? Рекомендуется
   как минимум второе в фазе 3; полностью асинхронный экспорт — по
   необходимости.
6. **Публичные заголовки/каталоги.** Делать физическую реорганизацию
   `include/` в фазе 4 или ограничиться CMake-видимостью + CI-проверкой
   слоёв? Физическая реорганизация улучшает контроль, но даёт большой diff.
7. **Совместимость текстов CLI.** Если при унификации политик обнаружится
   различие формулировок предупреждений (англ./рус.), считать ли текущий
   CLI-текст эталоном (сохранять) или допускается унификация с обновлением
   тестов? По умолчанию — сохранять существующий вывод.

---

## Приложение A. Ключевые ссылки на текущий код (для оценки объёма)

- `CMakeLists.txt:143–191` — определение `csolve_core` и его PUBLIC include.
- `CMakeLists.txt:198–206` — `csolve_applib` и include-каталог `gui`.
- `webui/CMakeLists.txt:67–77` — `csolve_webui_core` и его зависимости.
- `src/args.hpp:21–111` — 70 полей `Args`.
- `src/args.cpp:26–115` — `usageText`; `149–220` — `validateArgs`;
  `236–597` — `parseArgs`.
- `src/run.cpp:30–100` — CLI-конвейер и дублирующее форсирование SVG.
- `src/service.cpp:78–113` — `singleReportDoc`; `134–358` — `computeRun`
  (с печатью/отчётом); `361–415` — экспорт в ядре.
- `src/batch.cpp:62–421` — `runBatch` с записью файлов/графиков/отчёта;
  `src/batch.hpp:65–89` — `BatchResult` и `optional<ReportDoc>`.
- `src/batch_detail.hpp`, `src/batch_io.cpp`, `src/batch_output.cpp` —
  парсинг/вывод batch.
- `src/profile.hpp:65–75`, `src/inverse.hpp:59–65`, `src/depol.hpp`,
  `src/spectra.hpp`, `src/mixture.hpp`, `src/prepare.hpp` — зависимости от
  `Console`/`TableSource`; `src/tables.hpp:69–102` — `TableSource`.
- `gui/job.hpp`/`gui/job.cpp` — текущая модель фоновой задачи.
- `gui/app.cpp:35–51` — `stageName`; `307–347` — `drainJob`;
  `gui/app_actions.cpp:39–122` — запуск; `220–350` — экспорт.
- `gui/settings.cpp:151–175` — `configDir`; `183–540` — сериализация
  настроек.
- `gui/plot_views.cpp:28–907` — ImPlot-представления и вычисления.
- `webui/session.hpp:18–22` — включение `job.hpp`; `webui/session.cpp:34–49`
  — `stageName`; `369–446` — `startRun`; `609–739` — экспорт.
- `webui/state_json.cpp:100–400` — маппинг `Args`/входа/batch в JSON.
- `webui/view_model.cpp:24–512` — Plotly-view-модели.
- `webui/json_value.hpp` — отдельный `Json`-тип.
- `applib/tasks.cpp` — политики/автосохранение/отчёт batch.
- `tests/test_report_text.cpp` — golden-текст; `tests/test_settings.cpp`,
  `tests/test_service.cpp`.
- `docs/ARCHITECTURE.md`, `docs/wasm-bridge.md` — текущие контракты и
  ограничения.
