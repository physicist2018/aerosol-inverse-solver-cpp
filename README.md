# Aerosol Inverse Solver (C++ / Eigen)


## Что реализовано

- **Таблицы сечений** mkbase (`data.txt`, выбор столбцов по именам): `Cext`,
  `Cback`, `S11`, `S22`; внешние каталоги `--tables` и встроенные наборы
  `--type sphere|spheroid|agglomerate|agglomerate-cs`. Встроенные таблицы
  компилируются в бинарник (из `bases/`), поэтому запуск не требует каталога
  с данными; `--tables` и `CSOLVE_BASES` по-прежнему переопределяют источник.
  В бинарник попадает компактный контейнер CSB1: только используемые
  столбцы, значения в `float32` и общие x-сетки (см. «Сборка»).
- **Измерения JSON**: `m`, `backscatter`, `extinction`, `depolarization`.
- **Метод монотонных функций** (`--method monotone`, по умолчанию): NNLS с
  неотрицательными приращениями и регуляризацией гладкости.
- **B-сплайновый метод** (`--method spline`).
- **Порядок ядра** `--kernel-order 1..4` с пересчётом в `dV/dln r`.
- **Линейные решатели окон** `--solver svd|chol|qr`: по умолчанию SVD;
  нормальные уравнения + Холецкий (`chol`) и ColPiv QR (`qr`) с
  детерминированным откатом на SVD при вырождении. При `chol` число
  SVD-откатов печатается в лог (`solver chol: SVD fallback count = N`).
- **Выбор γ**: `fixed` (`γ = gamma-rel·‖A‖`), `cv` (LOO-кросс-валидация по сетке γ), `err` (минимум относительной невязки) — см. раздел «Выбор γ».
- **Ансамбль** лучших решений, огибающие, сглаживающий сплайн, кумулятивный
  объём `V(r)`, моменты и логнормальные моды.
- **Линейная деполяризация** `δ_l = (S11−S22)/(S11+S22)·100 %` по столбцам
  таблиц, на всех длинах волн входных данных; ограничение по измеренной `δ_l`
  (`--depol-ratio-cons`, режимы `func`/`rank`, вес `--depol-ratio-w`).
- **Спектры** `α(λ)`, `β(λ)`, `S(λ)=α/β`, `δ_l(λ)` по ансамблю: среднее,
  огибающие, измеренные и «полые» расчётные точки (`--spectra`,
  `--spectrum-points`, `--spectrum-wl-min/max`).
- **Смесь «сферы + несферы»** (`--type sphere+spheroid|sphere+agglomerate`):
  `K_mix = sfrac·K_sphere + (1−sfrac)·K_non`. Обе компоненты считаются при
  одном и том же размере `x = 2πr/λ` (общая r-сетка), а сферические сечения
  подгоняются под `(mre, mim)` несферы **билинейной интерполяцией по
  (mre, mim) при фиксированном x** (синтетическая сферическая таблица), а не
  выбором ближайшего узла; для `sphere+spheroid` сетки `m` совпадают и
  результат совпадает с точным выбором. Доля сфер — фиксация или сканирование
  (`--sphere-frac`, `--sfrac-min/max`, `--n-sfrac`). Общая x-область
  пересекается по обеим таблицам и всем каналам, поэтому `r0_min`/`r1_max`
  при необходимости подстраиваются (печатается `effective r0_min/r1_max`).
  Смешанные ядра `A`, δ_l и спектры используют одну и ту же интерполяцию;
  вывод доли сфер по концентрации и объёму. Нормировка `Cback`:
  sphere/spheroid — 4π, agglomerate — dσ; конвенция выбирается по семейству
  автоматически (`--table-cback auto`), `--table-cback dsigma|4pi` переопределяет.
- **Пакетный режим** `--batch`: разбор TXT-профиля, `--batch-thin`, ограничение
  гладкости `S=α/β` по высоте (`--lidar-ratio-cons`), файлы `dist_<H>.txt`,
  `spectrum_<H>.txt`, `moments.txt`, `refractive.txt`, `errors.txt`,
  `delpol.txt`, `lidar_ratios.txt`, `sphere_fraction.txt`, сводные графики.
- **Графики**: нативный SVG-рендерер без внешних зависимостей
  (header-only Signalsmith plot), формат `svg`; при запросе `pdf|png`
  формат переключается на `svg` с предупреждением. Оси OX/OY с засечками
  внутрь, сетка пунктиром (major) и точками (minor), утолщённые огибающие и
  приглушённые единичные решения, маркеры на вертикальных профилях. Подписи
  выводятся с `δ_a`, `σ`, `µm`, подстрочными (`_{...}`) и надстрочными
  (`^{...}`) индексами. Опции: `--out`, `--no-plot`, `--plot-format`,
  `--plot-font-size`, `--plot-best-limit`.
- **Отчёты `.docx/.odt`** (`--report`): консольный лог, применённые опции,
  таблицы и графики SVG. При `--report` формат графиков принудительно
  переключается на `svg`; в DOCX SVG встраивается через `asvg:svgBlip`
  (Word 2016+/LibreOffice), в ODT — как `draw:image`. При `--no-plot`
  документ содержит только текст и таблицы. Если графики уже записаны в
  файлы (batch — «Писать графики в файлы», одиночный — автосохранение после
  прогона), отчёт встраивает именно их, без повторной генерации.
- Консольный отчёт и JSON-результат с ключами, совпадающими с Go-версией.
- **Параллельный расчёт**: сборка матриц `A` и перебор решений распараллелены
  по независимым окнам `(m, r0, r1)`; число потоков — `--jobs N` (0 = авто)
  или `CSOLVE_JOBS`; результат детерминирован и не зависит от числа потоков.
- **GUI (`aerosol-inverse-solver-cpp-gui`, опционально)**: Dear ImGui + ImPlot, docking-раскладка,
  формы всех параметров, интерактивные графики (распределение, огибающие,
  коэффициенты, моменты, δ_l, спектры, ансамбль, диагностика `cond`/`||A||`),
  batch-таблица и сводные профили по высотам, автосохранение результатов в
  каталог из раздела «Выход». Встроенные редакторы JSON
  измерений и batch-профиля (таблица и сырой текст), прогресс и отмена
  расчёта, экспорт JSON, SVG-графиков и отчёта `.docx/.odt`. Поля, не
  относящиеся к выбранному методу (например, «Порядок регуляризации» при
  `spline`), блокируются.

## Не портировано

- `--tui` (GUI доступен отдельным бинарником `aerosol-inverse-solver-cpp-gui`, а не флагом CLI);
- растровый/PDF-вывод: нативный бэкенд умеет только SVG; при запросе `pdf|png`
  формат переключается на `svg` (для растра/PDF используйте внешний конвертер SVG);
- чтение сжатых таблиц `.gz` (поддерживается только несжатый `data.txt`).

## Сканирование показателя преломления (`--nmim`, `--mim-step`)

По умолчанию сканирование идёт по узлам дискретной решётки
`(mRe, mIm)` таблиц. Чтобы не пропустить оптимум между узлами,
можно сгустить сетку по `Im` билинейной интерполяцией ядер по
соседним узлам `(mRe, mIm)`:

- `--nmim N` — логарифмически-равномерная сетка из `N` точек
  `Im` между `imMin` и `imMax` для каждого `mRe` (для поглощающего
  конца `Im=0` сетка переходит в линейную, чтобы не уйти в
  `log(0)`).
- `--mim-step V` — альтернативный способ: задать множитель
  `V > 1` между соседними `Im` (лог-шаг); `N` вычисляется из
  диапазона. Взаимоисключают друг друга; если ни один не задан —
  сетка совпадает с узлами таблицы и артефакты байт-в-байт
  воспроизводят предыдущее поведение.

Поля пробрасываются и через workspace JSON
(`nMIm` : int, `mImStep` : number/null), и через GUI-форму
(webui/ParamsForm.js → секция «Дополнительно»). Действуют для
обычных табличных типов и для режима смеси (`sphere+agglomerate`
и т. п.) — синтетическое ядро для off-grid `Im` строится
билинейно по соседним узлам `(mRe, mIm)` той же таблицы.

## Сборка

Требования: CMake ≥ 3.20, компилятор с C++23, Eigen 3.3+. Графика рисуется
встроенным нативным SVG-рендерером (header-only Signalsmith plot), внешних
зависимостей (gnuplot и т.п.) не требуется.

Eigen ищется через `find_package(Eigen3)`; иначе CMake скачивает Eigen 3.4.0
(`-DCSOLVE_FETCH_EIGEN=OFF` отключает автоскачивание). Встроенные таблицы
упаковываются в бинарник на этапе сборки; после изменения `bases/**/data.txt`
достаточно пересобрать проект — `embedded_bases.cpp` перегенерируется
автоматически (или соберите с `-DCSOLVE_EMBED_BASES=OFF`).

Генератор `tools/embed_tables.cpp` оставляет только столбцы `x`, `Cext`,
`Cback`, `S11`, `S22`, хранит значения как little-endian `float32`, выносит
одинаковые x-сетки в общую таблицу и укладывает всё в контейнер CSB1
(CRC32). Готовый blob кодируется в base64 и компилируется в бинарник;
внешние библиотеки не требуются. Исходные `data.txt` остаются источником
истины: если понадобятся другие столбцы, базы нужно перегенерировать.

Linux/macOS:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Windows (MinGW-w64):

```bat
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Бинарник: `build/aerosol-inverse-solver-cpp` (`build\aerosol-inverse-solver-cpp.exe`).

### GUI

GUI не входит в CLI-бинарник и по умолчанию выключен, чтобы headless-сборки
и тесты не требовали OpenGL/X11:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCSOLVE_BUILD_GUI=ON
cmake --build build -j
```

Запуск:

```bash
# macOS — обычное приложение в формате .app
open build/gui/aerosol-inverse-solver-cpp-gui.app
# Linux / Windows
./build/gui/aerosol-inverse-solver-cpp-gui
```

После завершения расчёта окно «Результаты» само открывается на вкладке
«Распределение» (после пакетного — на «Batch»); из вкладок-редакторов
(«JSON измерений», «Batch-файл») переключение не уводит. Полоса прогресса
монотонна: доли идут только вперёд, без откатов между стадиями и высотами.

На macOS GUI собирается как приложение `aerosol-inverse-solver-cpp-gui.app` (Info.plist,
иконка, ad-hoc подпись). Идентификатор подписи задаётся переменной
`CSOLVE_MACOS_CODESIGN_IDENTITY` (по умолчанию `-`, то есть ad-hoc; пустое
значение отключает подпись). На Windows иконка встраивается в `.exe` через
`.rc` + `.ico`, на Linux — `.desktop` и PNG в тему `hicolor`.

При первой конфигурации CMake скачивает GLFW 3.5.1, Dear ImGui 1.91.9-docking
и ImPlot 0.16 через FetchContent (нужен доступ в сеть). Linux: нужны заголовки
OpenGL и X11 (`libgl1-mesa-dev libx11-dev libxext-dev libxrandr-dev
libxinerama-dev libxcursor-dev libxi-dev`); Wayland в этой сборке отключён.
macOS: OpenGL 3.2
(фреймворк OpenGL, deprecated, но работает); Windows: MinGW-w64.

Вместе с приложением кладётся `fonts/NotoSans-Regular.ttf` (Noto Sans, SIL OFL
1.1; CMake копирует его из `third_party/fonts/`). На macOS шрифт лежит в
`aerosol-inverse-solver-cpp-gui.app/Contents/Resources/fonts/`, на Linux и Windows — рядом с
бинарником. GUI сначала ищет этот файл, затем `CSOLVE_GUI_FONT`, затем
системные шрифты. Если ни один не найден, GUI запускается со стандартным
ASCII-шрифтом ImGui и предупреждает об этом в логе.

Раскладка (`imgui.ini`) и параметры расчёта (`settings.ini`, включая редактор
измерений) сохраняются при выходе и восстанавливаются при запуске. Каталог
настроек: `~/Library/Application Support/csolve-gui` (macOS),
`%APPDATA%\csolve-gui` (Windows), `$XDG_CONFIG_HOME/csolve-gui` или
`~/.config/csolve-gui` (Linux); рядом с исполняемым файлом — только как
запасной вариант. Каталог переопределяется переменной
`CSOLVE_GUI_CONFIG=/path/to/dir`. Старая `csolve-gui.ini` из текущего каталога
при первом запуске автоматически копируется в каталог настроек. Режим
`--selftest` не изменяет настройки и раскладку.

Workflow `release.yml` запускается по тегам вида `v1.2.3` и делает всё в
одном прогоне: сборка, тесты, упаковка и публикация GitHub Release. Три
целевые сборки:

| сборка | архив | содержимое |
|---|---|---|
| `linux-gcc-x86-64` | `aerosol-inverse-solver-cpp-linux-x86_64.tar.gz` | CLI + GUI + Web UI + WebView |
| `win_x86_64` | `aerosol-inverse-solver-cpp-windows-x86_64.zip` | CLI + GUI + Web UI + WebView + DLL |
| `mac_arm64` | `aerosol-inverse-solver-cpp-macos-arm64.zip` | CLI + GUI.app + Web UI + WebView.app |

Windows собирается один раз и даёт два результата: релизный zip и артефакт
`aerosol-inverse-solver-cpp-gui-windows-x64` (вкладка Actions) — тот же каталог,
«распаковал и запустил». Оба содержат `aerosol-inverse-solver-cpp.exe`,
`aerosol-inverse-solver-cpp-gui.exe`, `aerosol-inverse-solver-cpp-web.exe`,
`aerosol-inverse-solver-cpp-webview.exe`, `fonts/`, `README.md`, `LICENSE`
и все несистемные DLL рядом — запускаются без установленного MSYS2. Веб-статика
встроена в `.exe`, отдельный `webui-vue/` не нужен.
Набор DLL выводится из таблиц импорта PE-файлов (с рекурсией по зависимостям),
поэтому архив всегда содержит замыкание runtime-библиотек MinGW. Скрипт
`.github/scripts/package-windows.sh` заодно проверяет готовый каталог:
запускает `aerosol-inverse-solver-cpp.exe --version` с `PATH`, ограниченным `System32` — если
какого-то DLL не хватает, сборка падает и битый архив не публикуется.

При запуске из Finder macOS передаёт приложению рабочий каталог `/`, куда
нельзя писать; GUI в этом случае переключается на домашний каталог, поэтому
результаты с пустым каталогом «Выход» попадают в него.

Результаты одиночного расчёта после завершения автоматически сохраняются в
каталог из раздела «Выход»: `result.json` и `result.<ext>` (плюс панели
спектров). Если каталог пуст, используется текущий каталог. Batch пишет свои
файлы (`dist_*.txt`, `moments.txt`, `errors.txt`, …) в тот же каталог; при
пустом поле — в текущий. При внутреннем SVG-бэкенде формат графиков
принудительно переключается на `svg` с предупреждением.

Шрифт содержит латиницу, кириллицу и греческие символы (`α β γ δ λ σ µ`),
поэтому подписи осей и таблиц не зависят от набора шрифтов системы.

GUI и CLI используют один и тот же `csolve_core`: расчёт (`computeRun`),
прогресс/отмена и экспорт вынесены в `src/service.*` и `src/progress.hpp`.
Все релизные архивы содержат CLI, GUI, Web UI и WebView:
Linux x86_64 — `aerosol-inverse-solver-cpp`, `aerosol-inverse-solver-cpp-gui`,
`aerosol-inverse-solver-cpp-web`, `aerosol-inverse-solver-cpp-webview` (плюс
`fonts/` и `share/` с иконками; веб-статика встроена в исполняемые файлы),
macOS arm64 — те же
исполняемые файлы плюс `aerosol-inverse-solver-cpp-gui.app` и
`aerosol-inverse-solver-cpp-webview.app`, Windows x86_64 — соответствующие
`.exe` и DLL рядом. Пакет macOS подписан ad-hoc и не нотаризован,
поэтому после скачивания Gatekeeper может потребовать первый запуск через
правый клик → «Открыть» (либо снять quarantine:
`xattr -dr com.apple.quarantine aerosol-inverse-solver-cpp-gui.app`).

Smoke-проверка GUI (запускает небольшой демо-расчёт через рабочий поток и
завершает процесс с кодом 0/1):

```bash
./build/gui/aerosol-inverse-solver-cpp-gui.app/Contents/MacOS/aerosol-inverse-solver-cpp-gui --selftest   # macOS
./build/gui/aerosol-inverse-solver-cpp-gui --selftest                                # Linux/Windows
```

### Web UI

Браузерный интерфейс `aerosol-inverse-solver-cpp-web` повторяет функциональность Dear ImGui
приложения (параметры, редакторы, лог, все вкладки результатов, экспорт) и
работает как однопользовательское локальное приложение. Графики — Plotly
(SVG-рендеринг), ядро то же (`csolve_core`), а общая оркестрация (job,
настройки, автосохранение) вынесена в `csolve_applib`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCSOLVE_BUILD_WEBUI=ON
cmake --build build -j
./build/webui/aerosol-inverse-solver-cpp-web --open        # http://127.0.0.1:8765
```

При первой конфигурации CMake скачивает cpp-httplib (header-only) и
`plotly.min.js` (для офлайна; `-DCSOLVE_FETCH_PLOTLY=OFF` оставляет загрузку
Plotly с CDN). Сервер по умолчанию слушает `127.0.0.1` и не требует
аутентификации — это локальное однопользовательское приложение, не выставляйте
порт наружу без обратного прокси/авторизации.

Кривые и маркеры рисуются SVG-движком Plotly (`scatter`). WebGL (`scattergl`)
не используется: каждый такой график открывает два WebGL-контекста, а браузер
держит около 16 на страницу — на вкладке Batch (13+ графиков) контексты
вытеснялись, и часть графиков оставалась с осями без данных. Данные здесь
небольшие, поэтому SVG рисует их без потери отзывчивости. Тепловая карта
диагностики — тоже SVG. Доверительные «огибающие» строятся одной замкнутой
полилинией (`fill: 'toself'`), а не парой `tonexty`, чтобы маскированные точки
и разрывы не давали лишних заливок (`tools/test_bandtrace.js` проверяет
построение полигона).

После завершения расчёта активной становится вкладка с результатами:
«Распределение» для одиночного расчёта и «Batch» для пакетного. Вкладки-редакторы
(«JSON измерений», «Batch-файл») при завершении не закрываются, а при ошибке или
отмене вкладка не меняется.

Опции: `--host`, `--port`, `--static-dir DIR`, `--open`
(открыть браузер), `--selftest` (демо-расчёт без запуска сервера, код 0/1).
Статические файлы (Vue-клиент, `plotly.min.js`, `vue.esm-browser.prod.js`)
встраиваются в бинарник при сборке (`-DCSOLVE_EMBED_WEBUI=ON`, по умолчанию),
поэтому `webui-vue/` рядом с исполняемым файлом не нужен. `--static-dir DIR`
по-прежнему работает как запасной источник файлов, которых нет во встроенном
наборе.

### WebView

`aerosol-inverse-solver-cpp-webview` — отдельный исполняемый файл с нативным
окном: WKWebView на macOS, WebView2 на Windows и WebKitGTK на Linux. Внутри
окна — тот же Vue/Plotly интерфейс, что и у `csolve-web`; HTTP-сервер
поднимается в фоновом потоке на `127.0.0.1` и свободном порту.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCSOLVE_BUILD_WEBVIEW=ON
cmake --build build -j
# macOS
open build/webui/aerosol-inverse-solver-cpp-webview.app
# Linux / Windows
./build/webui/aerosol-inverse-solver-cpp-webview
```

Опция `CSOLVE_BUILD_WEBVIEW` по умолчанию включена на macOS/Windows и на
Linux при наличии `webkit2gtk-4.1`. Для Linux нужны `libgtk-3-dev` и
`libwebkit2gtk-4.1-dev`; на Windows требуется установленный WebView2 Runtime
(есть в Windows 11 и большинстве Windows 10).

Опции: `--host`, `--port 0` (0 — свободный порт), `--static-dir DIR`,
`--selftest` (проверка сервера без окна), `--help`.
На macOS WebView собирается в `.app` с иконкой; на Windows иконка встроена в
`.exe`, на Linux поставляются `.desktop` и PNG для `hicolor`.

Интерфейс — Vue 3 ESM-клиент: компонентная структура, декларативная
реактивность, Plotly; без сборщика. Статика и рантаймы Plotly/Vue
встраиваются в бинарник (`-DCSOLVE_EMBED_WEBUI=ON`, по умолчанию), так что
`.app`/`.exe` самодостаточны; `webui-vue/` рядом не требуется.

Открытие JSON/batch и кнопки «Сохранить в файл…» в WebView используют
**нативные диалоги ОС** (`NSOpenPanel`/`NSSavePanel` на macOS,
`GetOpenFileName`/`GetSaveFileName` на Windows, GTK FileChooser на Linux);
в обычном браузере — штатный file picker, File System Access API или
скачивание.

`--static-dir DIR` — запасной каталог статики для файлов, которых нет во
встроенном наборе (встроенные всегда в приоритете). `-DCSOLVE_EMBED_WEBUI=OFF`
отключает встраивание (тогда статика снова раскладывается в `webui-vue/` рядом
с бинарником или в `Contents/Resources` бандла). `-DCSOLVE_FETCH_VUE=OFF`
отключает скачивание рантайма Vue (тогда положите `vue.esm-browser.prod.js` в
`webui/vue/`).

### WASM-страница (браузер без сервера)

`csolve-wasm` — сборка того же Vue-интерфейса и ядра (`csolve_core`) под
Emscripten: приложение работает целиком в браузере, без сервера. Ядро
компилируется в WebAssembly, API (`/api/*`) обслуживает Web Worker через тот же
диспетчер, что и `csolve-web`; расчёт идёт на pthread-пуле, настройки хранятся
в IndexedDB (IDBFS). Экспорт (JSON/SVG/отчёт) приходит скачиванием файлов,
загрузка JSON/batch — штатным file picker.

```bash
source <emsdk>/emsdk_env.sh
emcmake cmake -S . -B build-wasm-web -DCMAKE_BUILD_TYPE=Release \
  -DCSOLVE_BUILD_TESTS=OFF -DCSOLVE_BUILD_GUI=OFF \
  -DCSOLVE_BUILD_WEBUI=OFF -DCSOLVE_BUILD_WEBVIEW=OFF \
  -DCSOLVE_BUILD_WASM=ON -DCSOLVE_EMBED_BASES=ON \
  -DCSOLVE_FETCH_EIGEN=ON -DFETCHCONTENT_SOURCE_DIR_EIGEN=<...>/eigen-src
cmake --build build-wasm-web --target csolve-wasm-web -j 8
# статика: build-wasm-web/webui/www/
```

Готовый каталог `www/` кладётся на любой статический хостинг; для GitHub Pages
есть workflow `.github/workflows/wasm-pages.yml` (push в `master` →
Settings → Pages → Source: GitHub Actions). Для pthreads
нужны заголовки COOP/COEP (`Cross-Origin-Opener-Policy: same-origin`,
`Cross-Origin-Embedder-Policy: require-corp`): на хостингах, которые их не
выставляют (GitHub Pages), их добавляет `coi-serviceworker.js` (service worker,
страница один раз перезагружается). Детали и ограничения (только встроенные
наборы таблиц, без внешних `--tables DIR`) — `docs/wasm-bridge.md`,
браузерные тесты — `tools/wasm-web`.

#### Скриншоты Vue-клиента

![Распределение](docs/screenshots/vue-distribution.png)

![Коэффициенты](docs/screenshots/vue-coefficients.png)

![Спектры](docs/screenshots/vue-spectra.png)

![JSON измерений](docs/screenshots/vue-json.png)

![Batch](docs/screenshots/vue-batch.png)

#### Паритет Vue ↔ Dear ImGui (ручной чеклист)

- [x] Режим (одиночный/Batch), блоки «Измерения» и «Batch-профиль».
- [x] Условные поля и disable: `spline`/`monotone`, `γ fixed`/`cv`/`err`,
  `depolRatioCons`, `spectra`, смесь `sphere+...`, демо, `hasMReal/hasMImag`;
  `regOrder`/`nonneg` — disabled.
- [x] Запуск/отмена, прогресс, статус, память, потоки (активно из всего), лог (автопрокрутка/очистка).
- [x] Вкладки: Распределение (+ кумулятивный объём), Коэффициенты (+таблица),
  Моменты, δ_l, Спектры, Ансамбль, Диагностика, Batch (таблица/высота/сводные),
  JSON измерений, Batch-файл.
- [x] Редакторы: структурные таблицы + «Текстовый режим» (применение при
  выключении), загрузка/сохранение по пути.
- [x] Экспорт JSON/SVG/отчёт (.docx/.odt), отчёт batch.
- [x] `--static-dir` для переопределения каталога статики.

API (JSON): `GET /api/state`, `POST /api/args`, `POST /api/flags`,
`POST /api/measurement`, `POST /api/measurement/parse`,
`POST /api/batch`, `POST /api/run?mode=single|batch`, `POST /api/cancel`,
`GET /api/status`, `GET /api/log?since=N`, `POST /api/log/clear`,
`GET /api/result/*`, `GET /api/batch/*`,
`POST /api/export/{json,plots,report,batch-report}`.
`GET /api/status` содержит, среди прочего, `memory` (RSS процесса, байты),
`threads` (рабочих потоков решателя после разрешения `0 = авто`,
и числа ядер) и `activeWorkers` (сколько воркеров реально
работает в текущий момент, 0 между стадиями).
Единицы величин совпадают с GUI; конвертация в µm³/см³ и маскирование
неположительных значений для лог-шкал выполняется на клиенте как в ImPlot.

## Запуск

Бинарник самодостаточен: встроенные таблицы скомпилированы в него, поэтому
`bases/` нужен только для `CSOLVE_BASES` и `--tables`.

```bash
./build/aerosol-inverse-solver-cpp                                   # демо, agglomerate
./build/aerosol-inverse-solver-cpp --data measurements.json --json out.json
./build/aerosol-inverse-solver-cpp --data measurements.json --type sphere
./build/aerosol-inverse-solver-cpp --type sphere+agglomerate --sphere-frac 0.5
./build/aerosol-inverse-solver-cpp --batch profile.txt --batch-out-dir results --lidar-ratio-cons
./build/aerosol-inverse-solver-cpp --data measurements.json --out result.svg
./build/aerosol-inverse-solver-cpp --data measurements.json --report report.docx
./build/aerosol-inverse-solver-cpp --batch profile.txt --batch-out-dir results --report report.odt
```

При `--report` формат графиков всегда `svg` (это требуется для встраивания в
документ); при явном `--out result.png` расширение меняется на `.svg`.

Входной JSON:

```json
{
  "m": { "real": 1.45, "imag": -0.005 },
  "backscatter": { "wavelengths_nm": [355, 532, 1064],
                   "coefficients": [1.44e-4, 1.05e-4, 5.93e-5] },
  "extinction":  { "wavelengths_nm": [355, 532],
                   "coefficients": [5.05e-4, 3.02e-4] },
  "depolarization": { "wavelengths_nm": [532], "coefficients": [18.3] }
}
```

Пакетный TXT (первая строка — заголовок, далее высота и значения):

```
Altitude b355 b532 b1064 a355 a532 dep532
500 7.8e-6 5.5e-6 2.7e-6 4.9e-4 3.0e-4 17.0
700 7.0e-6 5.0e-6 2.4e-6 4.5e-4 2.8e-4 nan
```

Столбцы: `b<nm>` — β, `a<nm>` — α, `dep<nm>` — измеренная δ_l (%). Полный
список опций — в разделе «Опции командной строки» ниже (краткая сводка:
`./build/aerosol-inverse-solver-cpp --help`).

Единицы: `β` — `1/(m·sr)`, `α` — `1/m`, радиусы — мкм, `dV/dln r` и `V` — в
`µm³/cm³`.

## Опции командной строки

`./build/aerosol-inverse-solver-cpp --help` печатает краткую сводку. Логические флаги принимают
необязательное значение `=true|false|1|0` (например, `--nonneg=false`). Опции
`--tables` и `--type` взаимоисключающие. Радиусы — мкм, `β` — `1/(m·sr)`,
`α` — `1/m`.

### Вход и таблицы сечений

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--data FILE` | демо | JSON с измерениями (`m`, `backscatter`, `extinction`, `depolarization`). Без `--data` считается демо на синтетике. |
| `--tables DIR` | — | внешние таблицы `DIR/mre_*_mim_*/data.txt`; переопределяет встроенные (взаимоисключимо с `--type`). |
| `--type NAME` | `agglomerate` | встроенный набор `sphere`, `spheroid`, `agglomerate`, `agglomerate-cs` или смесь `sphere+spheroid`, `sphere+agglomerate`. |
| `--table-extrapolate` | `false` | разрешить `x` вне диапазона таблиц (иначе ошибка). |
| `--table-ref-lambda-um V` | `2π` | опорная длина волны таблиц (масштаб ядра), мкм. |
| `--table-cback auto\|dsigma\|4pi` | `auto` | как трактовать `Cback`: `dsigma` — `dσ/dΩ`, `4pi` — `4π·dσ/dΩ`; `auto` берёт конвенцию семейства таблиц: sphere/spheroid — `4π·dσ/dΩ`, agglomerate/agglomerate-cs — `dσ/dΩ`, для внешних `--tables` — `dsigma`. Смешанные типы `sphere+…` игнорируют эту опцию (у них per-family конвенции по построению). |

### Метод, окна и базис

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--method monotone\|spline` | `spline` | монотонные неотрицательные приращения (NNLS) или B-сплайн. |
| `--degree N` | `1` | степень B-сплайна, 1..4 (только `spline`). |
| `--n-basis N` | `7` | число базисных функций на окно (`spline`). |
| `--v-bins N` | `0` | число бинов на окно (`monotone`), `0` — авто. |
| `--reg-order N` | `2` | порядок оператора гладкости `D`, 0..2 (0 — Тихонов, 1 — 1-я разность, 2 — 2-я); только `monotone` — для `spline` фиксируется в 2. |
| `--solver svd\|chol\|qr` | `chol` | решатель окна: SVD, нормальные уравнения + Холецкий или ColPiv QR; при вырождении `chol`/`qr` откатываются на SVD. При `chol` число SVD-откатов печатается в лог после перебора (`solver chol: SVD fallback count = N`). |
| `--kernel-order N` | `3` | искомое `dN/dS/dV/d(r⁴N)` по `dln r` (1..4); результат пересчитывается в `dV/dln r`. |
| `--r0-min/--r0-max V` | `0.05/0.3` | сканирование начала окна, мкм. |
| `--nr0 N` | `7` | число значений `r0`. |
| `--r1-min/--r1-max V` | `0.45/3.0` | сканирование конца окна, мкм (сверху ограничивается покрытием таблиц). |
| `--nr1 N` | `7` | число значений `r1`. |
| `--min-ratio V` | `4` | требование `r1 ≥ min-ratio·r0`; более узкие окна отбрасываются. |
| `--best V` | `50` | сколько лучших решений усреднять: целое число или доля (<1) от всех. |

> Для смеси (`sphere+...`) нижняя граница покрытия восстанавливается
> автоматически: если `--r0-min` ниже пересечения x-диапазонов таблиц, он
> поднимается (в лог печатается `effective r0_min`); верхняя граница
> (`r1_max`) аналогично ограничивается сверху.

### Выбор γ (регуляризация гладкости)

В каждом окне решается `[W A; γ D] c = [W g; 0]` — МНК (при `monotone` или
`--nonneg` — NNLS). `A` — матрица окна, `D` — конечные разности порядка
`--reg-order`, `W` — веса. `γ` задаёт компромисс «качество подгонки ↔
гладкость распределения»:

- **бо́льшее γ** → гладкое распределение, меньше осцилляций, хуже подгонка;
- **меньшее γ** → детальнее/осциллирующее решение, лучше подгонка (риск
  переобучения и неустойчивых компонент).

**Масштаб.** При `fixed` используется `γ = --gamma-rel · ‖A_окно‖₂`, где
`‖A‖₂` — спектральная норма (старшее сингулярное число) блока окна, поэтому
`--gamma-rel` безразмерен. По умолчанию `0.1`; практичный диапазон `0.01…1`:
меньше — детальнее, больше — глаже.

**Режимы `--gamma-select`:**

| Значение | Что делает | Когда использовать |
|---|---|---|
| `fixed` (по умолч.) | одно `γ = gamma-rel·‖A‖` на каждое окно | доверяете `--gamma-rel`; самый быстрый режим |
| `cv` | перебирает `γ` по сетке `10^[gamma-min, gamma-max]` (`ngamma` точек) и берёт `γ` с минимумом ошибки leave-one-out кросс-валидации | неизвестный шум / плохая обусловленность; устойчивый выбор. Дороже в `~ngamma` раз, а при `--nonneg` LOO считается прямым перебором (ещё `~nch` решений на точку) |
| `err` | перебирает `γ`; берёт `γ` с минимумом относительной невязки `mean_j |A c − g|/g` | быстрый диагностический вариант; смещён к малому `γ` (невязка монотонно падает с уменьшением `γ`, риск переобучения) — для реальных данных обычно предпочтителен `cv` |

Сетка перебора (`cv`/`err`): `10^[--gamma-min, --gamma-max]` (по умолчанию
`1e-7…1e5`), `--ngamma` значений (по умолчанию 41). Итоговое решение всегда
считается выбранным `--solver`; для `cv` оценочная кривая строится SVD (для
`qr` — QR), чтобы выбор `γ` не зависел от обусловленности нормальных
уравнений. Веса по умолчанию относительные (`1/g`) — каналы вносят равный
**относительный** вклад; `--absolute` переключает на единичные веса (равный
**абсолютный** вклад, тогда доминируют каналы с большими коэффициентами,
обычно `α`).

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--gamma-select fixed\|cv\|err` | `fixed` | стратегия выбора `γ` (см. выше). |
| `--gamma-rel V` | `0.1` | `γ = gamma-rel·‖A‖` для `fixed`. |
| `--gamma-min/--gamma-max E` | `-7/5` | диапазон **показателей** `log10 γ` для сканирования `cv`/`err`. |
| `--ngamma N` | `41` | число точек сканирования `γ`. |
| `--nonneg` / `--no-nonneg` | `true` | неотрицательное решение (NNLS). Для `monotone` обязательно. |
| `--absolute` | `false` | абсолютные (единичные) веса вместо относительных `1/g`. |
| `--no-zero-boundary` | `false` | снять нулевые граничные условия базиса (`spline`). |
| `--no-smooth` / `--smooth-lam V` | выкл. / `1e-4` | сглаживание итогового среднего сплайном и его `λ`. |
| `--r-split V` | `0.5` | граница «мелких/крупных» мод, мкм. |
| `--modes auto\|fit\|stat` | `stat` | способ оценки логнормальных мод. |

### Деполяризация и спектры

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--depol-ratio-cons` / `--no-depol-ratio-cons` | вкл. | учитывать измеренную `δ_l` как ограничение (применяется только при наличии измерений деполяризации). |
| `--depol-ratio-w V` | `0.001` | вес ограничения `δ_l`. |
| `--depol-ratio-mode func\|rank` | `func` | ограничение в функционале (`func`) или ранжирование решений (`rank`). |
| `--spectra` / `--no-spectra` | вкл. | считать `α(λ)`, `β(λ)`, `S=α/β`, `δ_l(λ)`. |
| `--spectrum-points N` | `40` | число точек спектральной сетки, 2..512. |
| `--spectrum-wl-min/--spectrum-wl-max NM` | авто | границы спектрального диапазона, нм. |

### Смесь `sphere+...`

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--sphere-frac V` | сканирование | фиксированная доля сфер (по концентрации), 0..1. |
| `--sfrac-min/--sfrac-max V` | `0/1` | диапазон сканирования доли сфер. |
| `--n-sfrac N` | `11` | число значений при сканировании, 1..1001. |

### Пакетный режим

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--batch FILE` | — | TXT-профиль по высотам (заголовок `Altitude ...`). |
| `--batch-out-dir DIR` | каталог файла | каталог выходных файлов batch. |
| `--batch-thin V` | `300` | окно усреднения по высоте, м (`0` — выкл.). |
| `--lidar-ratio-cons` | `false` | сглаживание `S=α/β` вдоль высоты. |
| `--lidar-ratio-w V` | `1` | вес ограничения `S(alt)`. |
| `--lidar-ratio-iter N` | `5` | число итераций ограничения. |

### Вывод и графики

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--json FILE` | — | записать JSON-результат. |
| `--out FILE` | `result.<ext>` | файл графика (при `--report` расширение форсируется в `.svg`). |
| `--out-dir DIR` | — | каталог для относительных путей вывода. |
| `--plot-format pdf\|png\|svg` | `svg` | формат графиков (только `svg`; `pdf`/`png` переключаются на `svg` с предупреждением). |
| `--plot-font-size V` | `12` | размер шрифта (`0` — авто, иначе 4..72). |
| `--plot-best-limit N` | `0` | максимум кривых лучших решений (`0` — все). |
| `--no-plot` | `false` | отключить графики. |
| `--report FILE` | — | отчёт `.docx`/`.odt` (графики встраиваются как SVG). |
| `--nr-out N` | `25` | число точек выходного распределения. |
| `--quad-order N` | `24` | порядок квадратуры Гаусса–Лежандра. |
| `--log-span V` | `0.1` | максимальный шаг `ln r` при квадратуре. |
| `--dx-max V` | `0.1` | шаг r-сетки ядра в единицах `x`. |

### Прочее

| Опция | По умолчанию | Назначение |
|---|---|---|
| `--m-real/--m-imag V` | `1.45/-0.005` | истинный `m` для демо-синтетики. |
| `--noise V --seed N` | `0 / 1` | шум демо-измерений и его seed. |
| `--jobs N`, `-j N` | `0` | число потоков (`0` — по числу ядер; см. `CSOLVE_JOBS`). |
| `--help`, `--version` | — | справка / версия. |

## Параллелизм

Расчёт распараллелен по независимым окнам `(m, r0, r1)`: каждая итерация
пишет в собственный слот результата, общих накопителей нет, поэтому результат
**детерминирован** и побайтово совпадает при любом числе потоков.

- Число потоков: `--jobs N` (0 — авто, по числу ядер) или переменная
  окружения `CSOLVE_JOBS`; по умолчанию задействуются все доступные ядра.
  Вызывающий поток входит в это число: `jobs = N` — ровно N потоков
  (N−1 вспомогательных плюс основной).
  В GUI — поле «Потоки (0 = авто)» в разделе «Дополнительно» или переменная
  окружения `CSOLVE_JOBS`.
- Параллелятся два самых дорогих этапа — сборка матриц `A` (`designBuild`) и
  перебор решений с подбором `γ` (`scanVariants`); в пакетном режиме — на
  каждой высоте. Вывод, графики и отчёты остаются последовательными, поэтому
  внешняя оркестрация однопоточная (без вложенного параллелизма).
- Отмена (`CancelToken`, кнопка в GUI) и отчёты о прогрессе работают и в
  многопоточном режиме.
- Воркеры запускаются с увеличенным стеком (8 МБ на POSIX): SVD по стековым
  матрицам требует больше дефолтных 512 КБ у `std::thread` на macOS.

## Тесты

```bash
ctest --test-dir build --output-on-failure
# либо напрямую, со списком тестов и фильтром по подстроке имени:
./build/csolve_tests --list
./build/csolve_tests Ensembl
```

85 тестов: сплайн, квадратура, B-сплайны, NNLS, разбор таблиц, геометрия бинов,
кумулятивный объём, порядки ядра, SVD-обусловленность, сглаживание, CLI,
аналитическая проверка δ_l, сетка спектров, встроенные таблицы, нормировка
смеси, билинейная интерполяция смеси по `(mre, mim)` и пересечение x-диапазонов,
сквозные прогоны monotone/spline/embedded, пакетный режим, смесь,
именование графиков, отчёты `.docx/.odt` (ZIP, XML, SVG), сервисный API
(`computeRun`, прогресс, отмена), round-trip JSON измерений, batch-текста и
настроек GUI, экспорт результата в заданный каталог, золотые тексты
консольных отчётов, ансамбль решений, значения `result.json`.

Кросс-платформенные допуски по `AccuracyStats_*` намеренно расширены
для GCC-платформ (Linux/Windows); см. пост-мортем
`docs/HOTFIX_v1.3.2_ACCURACY_CEILINGS.md`.

## Структура

```
include/csolve/core/    публичный API ядра (shim-ы к src/*.hpp)
include/csolve/data/    JSON, таблицы, embedded-блок
include/csolve/render/  plot, report, batch_report
include/csolve/app/     RunController, policy, view_models, workspace_state

src/                    реализация (приватная, не видна за пределами
                        своих CMake-таргетов)
src/common.*            константы, сетки, интерполяция, findInterval
src/strutil.hpp         общие строковые утилиты (trim, поля, parseDouble)
src/crc32.hpp           общий CRC-32 (CSB1-контейнер, ZIP-отчёты)
src/spline.*            кубический сплайн not-a-knot
src/linalg.*            SVD-МНК, NNLS, нормальные уравнения + LLT/LDLT, ленточный Холецкий
src/basis.*             Гаусс–Лежандр, B-сплайны, геометрия окон/бинов
src/tables.*            разбор data.txt, каталоги mre_*_mim_*, кэш
src/embedded.*          встроенные таблицы, скомпилированные в бинарник
src/kernels.*           K(r), порядок ядра
src/design.*            матрицы A для всех (m, окно)
src/inverse.*           γ, CV/Err, перебор (m, r0, r1)
src/ensemble.*          усреднение по лучшим решениям
src/smoothing.*         сглаживающий сплайн
src/stats.*             моменты и логнормальные моды
src/depol.*             S11/S22, δ_l, ограничение δ_l, ранжирование
src/spectra.*           α(λ), β(λ), S(λ), δ_l(λ), средние распределения
src/mixture.*           смесь sphere+X, смешанные ядра и δ_l
src/prepare.*           таблицы/покрытие/ядра для прогона
src/profile.*           итоговый профиль (δ_l, спектры, моменты)
src/plot.*              публичный API графиков (обёртки над нативным бэкендом)
src/plot_internal.*     нативный SVG-рендерер (header-only Signalsmith plot)
src/batch.*             пакетный режим, ограничение S(alt), файлы и графики
src/json.*              минимальный JSON-парсер/писатель
src/service.*           расчёт и экспорт без CLI (общие для CLI и GUI)
src/progress.hpp        стадии, прогресс и кооперативная отмена
src/parallel.hpp        пул воркеров (parallelFor) и число потоков (--jobs/CSOLVE_JOBS)
src/args.*              командная строка и общая валидация параметров
src/report.*            консольный отчёт
src/report_doc.*        отчёты .docx/.odt: ZIP, DOCX/ODT XML, встраивание SVG

app/                    общая оркестрация CLI/GUI/webui
cli/                    адаптер командной строки (parseArgs, runMain, usageText)
gui/                    Dear ImGui приложение: формы, редакторы, ImPlot, batch
webui/                  браузерный UI (csolve-web) и WebView-окно (csolve-webview):
                        cpp-httplib, JSON API, Plotly, webview/webview; Vue-статика
                        встраивается в бинарник при сборке (webui_assets.*)
tests/                  unit + сквозные тесты
tools/                  генераторы встроенных таблиц и статики Web UI; make_icons.py (.icns/.ico/PNG);
                        tools/check_layers.py — ctest, проверяет границы слоёв
icons/                  готовые иконки (macOS/Windows/Linux); исходник WebView —
                        icons/src/csolve-webview.svg, исходник GUI —
                        gui/csolve-icon.svg
cmake/                  Info.plist.in и CsolveAppIcons.cmake (бандлы/иконки)
third_party/            vendored Signalsmith plot (0BSD), Noto Sans (OFL)
bases/                  исходные таблицы (data.txt), встраиваются при сборке
```

Фронтенды (`cli/`, `gui/`, `webui/`, `tests/`) подключают модельные
заголовки только через префикс `csolve/<layer>/...`. CMake объявляет
`src/` для всех библиотечных таргетов как `PRIVATE`, поэтому попытка
достать `spline.hpp` через `#include "spline.hpp"` из UI ломает сборку.
Статически ту же проверку делает `tools/check_layers.py` (включён в
ctest как `csolve_layers`).

## Матрицы на стеке

Рабочие матрицы решателя ограничены по размеру (`nch ≤ 32`, неизвестных
`≤ 64`, строк `≤ 96`) и имеют тип

```cpp
Eigen::Matrix<double, Dynamic, Dynamic, ColMajor, 96, 64>
```

— память внутри объекта (стек), размеры динамические в пределах максимума.
Предвычисленные матрицы `A` для всех окон хранятся одним массивом.

## Лицензия

GPL-3.0-or-later. См. `LICENSE`.
