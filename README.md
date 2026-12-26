---
mainfont: "Times New Roman"
monofont: "FiraCode Nerd Font Mono"
---
# Aerosol Inverse Solver

Восстановление микрофизических параметров аэрозоля по оптическим измерениям
лидара: распределения объёма частиц по размерам `dV/dln r`, эффективного
радиуса, концентрации, площади поверхности, показателя преломления и
линейной деполяризации. Метод — регуляризованное решение обратной задачи
с неотрицательными ограничениями и ансамблевой стабилизацией по окнам
параметров. C++23 + Eigen, единое ядро для CLI, GUI и Web.

> GitHub рендерит LaTeX-формулы в разделах 2 и 3 нативно (MathJax):
> inline — `$ \dots $`, block — `$$ \dots $$`. В локальном
> `git preview` они показываются как plain text.

> Полная архитектура — в [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).
> История решений по обратной задаче — в [`PARALLELIZATION_PLAN.md`](PARALLELIZATION_PLAN.md).
> Изменения по версиям — в [`CHANGELOG.md`](CHANGELOG.md).

---

## Содержание

1. [Что это такое](#1-что-это-такое)
2. [Физика задачи](#2-физика-задачи)
3. [Алгоритм](#3-алгоритм)
4. [Системные требования](#4-системные-требования)
5. [Сборка](#5-сборка)
6. [Запуск](#6-запуск)
7. [Пользовательский интерфейс](#7-пользовательский-интерфейс)
8. [Входные данные](#8-входные-данные)
9. [Выходные данные](#9-выходные-данные)
10. [Опции командной строки](#10-опции-командной-строки)
11. [Параллелизм и детерминизм](#11-параллелизм-и-детерминизм)
12. [Тестирование](#12-тестирование)
13. [Структура проекта](#13-структура-проекта)
14. [Расширение](#14-расширение)
15. [Известные ограничения](#15-известные-ограничения)

---

## 1. Что это такое

`aerosol-inverse-solver-cpp` — программа для решения обратной задачи
лидарного зондирования атмосферного аэрозоля. По измеренным коэффициентам
обратного рассеяния `β(λ)`, ослабления `α(λ)` и линейной деполяризации
`δ_l(λ)` она восстанавливает:

- распределение объёма частиц по размерам `dV/dln r`,
- эффективный радиус `r_eff`,
- объёмную концентрацию `V`, счётную концентрацию `N`, площадь поверхности `S`,
- показатель преломления `m = mRe − i·mIm` (при наличии нескольких длин волн),
- долю сферических частиц `sfrac` (в режиме смеси «сферы + несферы»).

### Поставляется в четырёх вариантах

| Бинарник | Назначение | Зависимости |
|---|---|---|
| `aerosol-inverse-solver-cpp` | CLI: одиночный расчёт и пакетный режим | только системные библиотеки C++ |
| `aerosol-inverse-solver-cpp-gui` | Dear ImGui + ImPlot, docking-раскладка, графики, экспорт | OpenGL + X11 (Linux) / OpenGL (macOS, deprecated) / MinGW (Windows) |
| `aerosol-inverse-solver-cpp-web` | HTTP-сервер с тем же JSON API | только сетевой стек |
| `aerosol-inverse-solver-cpp-webview` | WebView-обёртка вокруг `csolve-web` | платформенный WebView |
| WASM-страница | Браузер без сервера: Vue UI + WASM-модуль + Web Worker | публикуется на GitHub Pages |

Все варианты используют **одно и то же ядро `csolve_core`** — расчёт
выполняется одной и той же функцией `computeRun` / `runBatch`.

### Что не портировано из Go-версии

- `--tui` (терминальный UI) — есть отдельный GUI-бинарник.
- Растровый/PDF-вывод графиков — внутренний бэкенд рисует только SVG;
  для PDF/PNG используйте внешний конвертер SVG.
- Чтение сжатых таблиц `.gz` — только несжатый `data.txt`.

---

## 2. Физика задачи

### 2.1. Прямая задача

Интегральное уравнение лидарного сигнала для монодисперсной фракции радиуса
$r$ в безразмерной переменной рассеяния $x = 2\pi r / \lambda$:

$$
g_j(r) = \int K_j\bigl(x(r)\bigr)\, \varphi(r)\, dr, \qquad
x = \frac{2\pi r}{\lambda}.
$$

Здесь $g_j$ — измеренное значение в $j$-м канале ($\beta$, $\alpha$,
$\delta_l$), $K_j(x)$ — ядро прямой задачи, $\varphi(r)$ — функция
распределения. В проекте доступны четыре порядка ядра (`--kernel-order 1..4`):

$$
K^{(k)}(r) \;=\; K(x(r)) \cdot x(r)^{k}, \qquad k \in \{1,2,3,4\}.
$$

| `--kernel-order` | Множитель $x^k$ | Физический смысл |
|---|---|---|
| 1 | $x$        | число частиц $\mathrm{d}N/\mathrm{d}r$ |
| 2 | $x^2$      | сечение рассеяния на одну частицу |
| 3 | $x^3$      | объём частиц $\mathrm{d}V/\mathrm{d}r$ (**по умолчанию**) |
| 4 | $x^4$      | вспомогательный (4-й момент) |

По умолчанию (`$k = 3$`) инверсия возвращает объёмное распределение.
Для согласования с лидарным сообществом (EARLINET, GALION) результат
пересчитывается в стандартное представление

$$
\frac{\mathrm{d}V}{\mathrm{d}\ln r} \;=\; r \cdot \frac{\mathrm{d}V}{\mathrm{d}r}
\;=\; r \cdot \varphi(r).
$$

### 2.2. Обратная задача

Для каждого канала измерения формируется линейное уравнение относительно
вектора коэффициентов $c$ разложения по базису (B-сплайны или монотонные
приращения):

$$
g_j \;=\; A_j\, c \;+\; \varepsilon_j,
\qquad j = 1,\dots,n_{\mathrm{ch}}.
$$

- $g_j \in \mathbb{R}$ — измеренное значение ($\beta$, $\alpha$, $\delta_l$);
- $A_j \in \mathbb{R}^{1 \times n_{\mathrm{basis}}}$ — строка матрицы дизайна;
- $c \in \mathbb{R}^{n_{\mathrm{basis}}}$ — вектор коэффициентов
  ($n_{\mathrm{basis}} \le 64$);
- $\varepsilon_j$ — шум измерения.

Задача **некорректна** по Адамару: малое возмущение $g$ даёт большое
возмущение $c$. Решение — расширенная система Тыжова / Тихонова:

$$
\begin{pmatrix} W A \\ \gamma D \end{pmatrix} c \;=\;
\begin{pmatrix} W g \\ 0 \end{pmatrix}.
$$

- $W = \mathrm{diag}(1/\sigma_j)$ — весовая матрица из относительной
  погрешности измерений;
- $\gamma \ge 0$ — параметр регуляризации (гладкости);
- $D$ — оператор гладкости порядка `regOrder` ($0, 1$ или $2$).

Дополнительное ограничение неотрицательности

$$
c_i \;\ge\; 0, \qquad i = 1,\dots,n_{\mathrm{basis}},
$$

реализуется через NNLS (метод активного множества Lawson–Hanson) и даёт
физически осмысленное распределение.

### 2.3. Метод «монотонных функций» (по умолчанию)

Идея: каждая неизвестная $c_i$ — это **приращение** распределения между
соседними узлами сетки по $\ln r$; базис выбран так, чтобы
$\mathrm{d}V/\mathrm{d}\ln r \ge 0$ выполнялось автоматически. Это
избавляет от явного NNLS — решается обычный МНК.

### 2.4. Метод B-сплайнов (`--method spline`)

Стандартный подход: B-сплайны степени `degree` ($1\dots 4$) с параметром
сглаживания; неотрицательность через NNLS на коэффициентах.

### 2.5. Ансамбль решений

Одна обратная задача имеет много решений: разные
$(m, r_0, r_1, \mathrm{degree})$ дают разные $c$. Чтобы получить
**устойчивую** оценку, программа:

1. сканирует сетку $(m_{\mathrm{Re}} \times m_{\mathrm{Im}} \times r_0 \times r_1 \times \mathrm{degree})$;
2. для каждой точки решает СЛАУ при выбранном $\gamma$;
3. ранжирует решения по средней относительной невязке, опционально с
   учётом $\delta_l$ и лидарного отношения $S = \alpha / \beta$;
4. усредняет топ-$N$ лучших (`--best N`); разброс даёт оценку
   неопределённости:

$$
\bar{c} \;=\; \frac{1}{N}\sum_{i=1}^{N} c^{(i)},
\qquad
\sigma_c^2 \;=\; \frac{1}{N-1}\sum_{i=1}^{N}\bigl(c^{(i)}-\bar{c}\bigr)^2.
$$

---

## 3. Алгоритм

### 3.1. Конвейер расчёта

```
┌─────────────┐   ┌──────────────┐   ┌─────────────┐   ┌──────────────┐
│ Подготовка  │ → │ Дизайн матриц│ → │ Перебор γ + │ → │ Ранжирование │
│ prepareRun  │   │ designBuild  │   │ scanVariants│   │  + ансамбль  │
└─────────────┘   └──────────────┘   └─────────────┘   └──────────────┘
                                                                │
                                                                ▼
                                                       ┌─────────────────┐
                                                       │ Моменты, моды,  │
                                                       │ δ_l, спектры    │
                                                       └─────────────────┘
```

| Этап | Функция | Где |
|---|---|---|
| Подготовка таблиц и ядер | `prepareRun` | `src/prepare.cpp` |
| Сборка матриц `A` для всех окон | `designBuild` | `src/design.cpp` |
| Перебор `(m, r0, r1, γ)` | `scanVariants` | `src/inverse.cpp` |
| Ансамбль лучших решений | `ensemble` | `src/ensemble.cpp` |
| Моменты, моды, δ_l, спектры | `profileFinalize` | `src/profile.cpp` |
| Консольный отчёт | `report` | `src/report.cpp` |
| Графики SVG | `plot` | `src/plot.cpp` |
| Документ `.docx`/`.odt` | `report_doc` | `src/report_doc.cpp` |

Этапы соответствуют `enum class Stage` (`Prepare`, `Design`, `Scan`,
`Output`, `Spectra`, `Done`) — используются для прогресс-бара и
отмены через `CancelToken`.

### 3.2. Выбор параметра регуляризации γ

Три стратегии (`--gamma-select`):

- **`fixed`** — `γ = gamma-rel · ||A||`. Детерминированно, быстро. По
  умолчанию `gamma-rel = 0.1`.
- **`cv`** — leave-one-out кросс-валидация по сетке `γ` (от
  `gammaMin` до `gammaMax`, `ngamma` точек, логарифмически). Закрытая
  форма для МНК; brute-force для NNLS.
- **`err`** — минимум средней относительной невязки на сетке `γ`.

### 3.3. Линейный решатель (`--solver`)

- **`svd`** (по умолчанию для `--gamma-select cv`) — SVD МНК с отсечкой
  $r_{\mathrm{cond}} = \varepsilon \cdot \max(m,n)$ (как
  `numpy.linalg.lstsq`). Самый стабильный.
- **`chol`** (по умолчанию для `--gamma-select fixed`) — нормальные
  уравнения

  $$
  M(\gamma) \;=\; A^{\mathsf T} W^{2} A \;+\; \gamma^{2} D^{\mathsf T} D,
  \qquad G \;=\; A^{\mathsf T} W^{2} A,
  $$

  с кэшированием $G$, решаемые через LLT $\to$ LDLT. При
  $\mathrm{cond}(\mathrm{aug}) \gtrsim 10^{5}$ или $\gamma = 0$
  автоматический откат на SVD; число откатов печатается в логе:

  ```
  solver chol: SVD fallback count = N
  ```
- **`qr`** — `Eigen::ColPivHouseholderQR` без нормальных уравнений.
  Устойчив, $\sim 3\times$ быстрее SVD на `cv`-выборе.

### 3.4. Линейная деполяризация

Линейное деполяризационное отношение вычисляется из элементов матрицы
рассеяния $S_{11}$, $S_{22}$ таблиц mkbase:

$$
\delta_l \;=\; \frac{S_{11} - S_{22}}{S_{11} + S_{22}} \cdot 100\,\%.
$$

Используется двумя способами:

- **прямой сигнал** — отдельный канал измерения;
- **дополнительное ограничение** — $\delta_l^{\mathrm{model}} \approx
  \delta_l^{\mathrm{measured}}$ через строки в расширенной СЛАУ
  (`--depol-ratio-cons func|rank`, `--depol-ratio-w` — вес).

### 3.5. Смесь «сферы + несферы»

Для `sphere+spheroid` или `sphere+agglomerate` ядро прямой задачи —
выпуклая комбинация:

$$
K_{\mathrm{mix}}(r) \;=\; s \cdot K_{\mathrm{sphere}}(r) \;+\;
(1 - s) \cdot K_{\mathrm{non\text{-}sphere}}(r),
\qquad s \in [0, 1].
$$

Сферическое ядро при не-сеточном $(m_{\mathrm{Re}}, m_{\mathrm{Im}})$
строится билинейной интерполяцией по соседним узлам исходной таблицы
**при фиксированном $x = 2\pi r / \lambda$** — это даёт гладкое ядро,
а не выбор ближайшего узла. Доля сфер $s$ либо фиксируется
(`--sphere-frac`), либо сканируется (`--sfrac-min/max`, `--n-sfrac`).

### 3.6. Сканирование показателя преломления (v1.3.0+)

Узлы дискретной решётки $(m_{\mathrm{Re}}, m_{\mathrm{Im}})$ в таблицах
mkbase могут быть грубыми. Чтобы не пропустить оптимум между ними, по
$m_{\mathrm{Im}}$ строится сгущённая сетка двумя способами:

- `--nmim N` — равномерно-логарифмическая сетка из $N$ точек между
  $\mathrm{Im}_{\min}$ и $\mathrm{Im}_{\max}$ для каждого
  $m_{\mathrm{Re}}$ (для поглощающего конца сетка переходит в линейную);
- `--mim-step V` — логарифмический шаг $V > 1$ между соседними
  $m_{\mathrm{Im}}$.

Поля взаимоисключающие; если ни одно не задано — сетка совпадает с
узлами таблицы (бит-в-бит воспроизводит старое поведение).

### 3.7. Пакетный режим

`--batch` принимает TXT-профиль (β, α на нескольких высотах) и
рассчитывает инверсию **для каждой высоты отдельно** с лидарным
ограничением `S = α/β` между соседними точками
(`--lidar-ratio-cons`, `--batch-thin`). Выход — набор файлов в
указанном каталоге:

- `dist_<H>.txt` — распределение на каждой высоте;
- `moments.txt` — моменты (r_eff, V, N, S);
- `refractive.txt` — восстановленный `m`;
- `errors.txt` — невязки;
- `delpol.txt` — δ_l по высотам;
- `lidar_ratios.txt` — `S(alt)`;
- `sphere_fraction.txt` — доля сфер (для режима смеси);
- сводные графики.

---

## 4. Системные требования

### 4.1. Минимум для CLI

| Компонент | Требование |
|---|---|
| ОС | Linux, macOS, Windows (MinGW-w64) |
| Компилятор | C++23: Clang ≥ 16, GCC ≥ 13, MSVC 19.34+ (не тестируется, см. раздел 15) |
| CMake | ≥ 3.20 |
| Линейная алгебра | Eigen 3.3+ (есть auto-fetch 3.4.0) |
| Системные библиотеки | `pthread`, `libm` |
| RAM | ~256 МБ для одиночного расчёта; больше при плотных сетках `(m, r0, r1)` |
| Диск | ~50 МБ (исходники + бинарь + встроенные таблицы `bases/`) |

### 4.2. Для GUI (`aerosol-inverse-solver-cpp-gui`)

Дополнительно:

| ОС | Пакеты |
|---|---|
| Linux | `libgl1-mesa-dev libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev` (Wayland отключён) |
| macOS | OpenGL 3.2 (фреймворк OpenGL, deprecated, но работает) |
| Windows | MinGW-w64 |

CMake автоматически скачивает через FetchContent:

- GLFW 3.5.1,
- Dear ImGui 1.91.9-docking,
- ImPlot 0.16.

Нужен доступ в сеть на этапе первой конфигурации; отключается флагом
`-DCSOLVE_FETCH_IMGUI=OFF`.

### 4.3. Для Web UI (`aerosol-inverse-solver-cpp-web`)

Только сетевой стек. Минимальные требования, по сути те же, что для CLI.

### 4.4. Для WASM-сборки (только сборка)

- Emscripten 7.0.5 (используется в CI через кеш);
- Node.js (только для Playwright-смоука в CI).

Запуск WASM-страницы у пользователя — любой современный браузер с
поддержкой `SharedArrayBuffer` (Chrome ≥ 95, Firefox ≥ 79, Safari ≥ 15.2).

### 4.5. Шрифты

Шрифт Noto Sans Regular (латиница, кириллица, греческие символы)
поставляется в `third_party/fonts/NotoSans-Regular.ttf` под лицензией
SIL OFL 1.1; CMake копирует его в ресурсы приложения. GUI ищет сначала
этот файл, затем `CSOLVE_GUI_FONT`, затем системные шрифты.
Подписи осей (`α β γ δ λ σ µ`), индексы (`m^{2}`, `r_{eff}`) работают
независимо от системного набора.

---

## 5. Сборка

### 5.1. CLI (минимальная сборка)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Бинарь: `build/aerosol-inverse-solver-cpp`.

### 5.2. GUI

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCSOLVE_BUILD_GUI=ON
cmake --build build -j
```

Запуск:

```bash
# macOS
open build/gui/aerosol-inverse-solver-cpp-gui.app
# Linux / Windows
./build/gui/aerosol-inverse-solver-cpp-gui
```

macOS-сборка — полноценный `.app` с Info.plist и иконкой; подпись
ad-hoc по умолчанию (`CSOLVE_MACOS_CODESIGN_IDENTITY=-`; пустое значение
отключает подпись). Windows — иконка встраивается в `.exe` через `.rc`,
Linux — `.desktop` и PNG в тему `hicolor`.

### 5.3. Web UI / WebView

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCSOLVE_BUILD_WEB=ON
cmake --build build -j
```

### 5.4. WASM (только сборка, для проверки)

```bash
cmake -S . -B build-wasm-web \
  -DCSOLVE_BUILD_WASM=ON \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/emsdk/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake
cmake --build build-wasm-web --target csolve-wasm-web -j
```

Результат — статический каталог `build-wasm-web/webui/www/`,
готовый к публикации.

### 5.5. Опции конфигурации

| Флаг CMake | Что делает |
|---|---|
| `-DCSOLVE_BUILD_GUI=ON` | собрать Dear ImGui GUI |
| `-DCSOLVE_BUILD_WEB=ON` | собрать HTTP-сервер |
| `-DCSOLVE_BUILD_WASM=ON` | собрать WASM (нужен Emscripten toolchain) |
| `-DCSOLVE_FETCH_EIGEN=OFF` | не скачивать Eigen автоматически (использовать системный через `find_package`) |
| `-DCSOLVE_FETCH_IMGUI=OFF` | не скачивать GLFW/ImGui/ImPlot |
| `-DCSOLVE_EMBED_BASES=OFF` | не встраивать таблицы в бинарь (использовать внешний `--tables DIR`) |

### 5.6. Windows MinGW-w64

```bat
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Набор DLL для релизного архива выводится из таблиц импорта PE-файлов
с рекурсией по зависимостям; скрипт `.github/scripts/package-windows.sh`
дополнительно проверяет готовый каталог, запуская бинарь с `PATH`,
ограниченным `System32` — битый архив не публикуется.

### 5.7. Встроенные таблицы сечений

При сборке CMake вызывает `tools/embed_tables.cpp`, который читает
`bases/**/data.txt`, оставляет только столбцы `x`, `Cext`, `Cback`,
`S11`, `S22`, хранит значения как little-endian `float32`, выносит
одинаковые x-сетки в общую таблицу, укладывает всё в контейнер CSB1
(CRC32). Готовый blob в base64 компилируется прямо в бинарник —
внешние библиотеки не нужны, запуск работает без каталога данных.

При изменении `bases/**/data.txt` достаточно пересобрать проект —
`embedded_bases.cpp` перегенерируется автоматически.

---

## 6. Запуск

### 6.1. Демо (без входного файла)

```bash
aerosol-inverse-solver-cpp
```

Запускается встроенный синтетический пример: два канала (`β(532)`,
`α(532)`), два показателя преломления, прямое моделирование, инверсия,
ансамбль. Удобно проверить установку.

### 6.2. Одиночное измерение

```bash
aerosol-inverse-solver-cpp --data measurement.json
```

JSON-формат — см. раздел 8.

### 6.3. Пакетный режим

```bash
aerosol-inverse-solver-cpp --batch profile.txt --out ./results
```

`profile.txt` — колонки высот и измерений; подробнее — раздел 8.3.

### 6.4. Web UI (HTTP-сервер)

```bash
aerosol-inverse-solver-cpp-web --port 8080 --docroot ./webui
# открыть http://localhost:8080/
```

### 6.5. WebView

```bash
aerosol-inverse-solver-cpp-webview --port 8080
```

Открывает платформенный WebView с тем же UI, что и HTTP-сервер.

### 6.6. WASM-страница

Публикуется автоматически в GitHub Pages при push в `master` (через
workflow `.github/workflows/wasm-pages.yml`). URL:
<https://physicist2018.github.io/aerosol-inverse-solver-cpp/>.

---

## 7. Пользовательский интерфейс

### 7.1. CLI

Консольный отчёт с прогрессом, разделами и графиками в SVG.
Параметры — аргументами командной строки или через `settings.json`
(см. `csolve-web` JSON API). Текстовый лог идёт в stderr,
графики и `result.json` — в каталог из `--out`.

### 7.2. GUI (`aerosol-inverse-solver-cpp-gui`)

Dear ImGui 1.91.9-docking + ImPlot 0.16. Docking-раскладка,
сохранение в `imgui.ini`, формы всех параметров, интерактивные графики:

- Распределение `dV/dln r` с огибающими ансамбля;
- Коэффициенты восстановленные/измеренные;
- Моменты (`r_eff`, `V`, `N`, `S`);
- Линейная деполяризация `δ_l(λ)` и по высотам;
- Спектры `α(λ)`, `β(λ)`, `S(λ)`, `δ_l(λ)`;
- Ансамбль решений с единичными кривыми;
- Диагностика `cond` / `||A||`;
- Batch-таблица и сводные профили по высотам.

Встроенные редакторы JSON измерений и batch-профиля (таблица + сырой
текст). Прогресс и отмена — фоновое выполнение (`gui/job.cpp`)
через `CancelToken` / `ProgressFn`. Автосохранение результатов в
каталог из раздела «Выход».

Каталог настроек:

- macOS: `~/Library/Application Support/csolve-gui`
- Windows: `%APPDATA%\csolve-gui`
- Linux: `$XDG_CONFIG_HOME/csolve-gui` или `~/.config/csolve-gui`

Переменная `CSOLVE_GUI_CONFIG=/path/to/dir` переопределяет. Старая
`csolve-gui.ini` из текущего каталога автоматически копируется при
первом запуске.

### 7.3. Web UI (Vue 3)

Тот же набор графиков, что в GUI. Без сборщика: ESM-импорты
`vue.esm-browser.prod.js`, компоненты в `webui/vue/components/*.js`.
JSON API тот же, что у CLI (POST/GET на `/api/*`). Состояние —
`WorkspaceState` JSON, сериализуется через `csolve::app::workspace_json`.

### 7.4. WebView

Платформенный WebView (WebKit/WKWebView на macOS, WebView2 на Windows,
WebKitGTK на Linux) с тем же Vue UI. Бинарь `aerosol-inverse-solver-cpp-webview`
запускает локальный HTTP-сервер на свободном порту и открывает его.

### 7.5. WASM-страница

Без сервера: Vue UI + WASM-модуль `csolve-wasm` в Web Worker'е
(обеспечивает SharedArrayBuffer для pthread-пула). COOP/COEP через
`coi-serviceworker.js` (только для GitHub Pages, не умеющего слать
эти заголовки). Состояние персистится через IDBFS. После первой
загрузки service worker делает reload с `setTimeout(250)` settle
delay, чтобы не гоняться с in-flight запросами ассетов
в Chromium-форках (Yandex Browser и т. п.).

Диагностика на месте: в DevTools Console
`await import('/diag.js'); diag.install();` затем reload и
`JSON.stringify(diag.dump(), null, 2)` собирает console errors,
page errors, unhandled rejections, fetch() / Worker() events,
service-worker registration, `crossOriginIsolated`, `__CSOLVE_WASM`.

---

## 8. Входные данные

### 8.1. JSON измерения (одиночный режим)

```json
{
  "channels": [
    {"wavelength_nm": 532, "kind": "backscatter", "value": 2.3e-6, "sigma_rel": 0.05},
    {"wavelength_nm": 532, "kind": "extinction", "value": 8.1e-6, "sigma_rel": 0.15},
    {"wavelength_nm": 1064, "kind": "backscatter", "value": 5.7e-7, "sigma_rel": 0.05}
  ],
  "depolarization": [
    {"wavelength_nm": 532, "value": 0.18, "sigma": 0.03}
  ]
}
```

Поле `units`: `beta` в `1/(m·sr)`, `alpha` в `1/m`. Принимается также
формат Go-версии.

### 8.2. Демо (синтетические данные)

Если `--data` не задан или `__CSOLVE_WASM = true` без файла —
используется встроенный синтетический пример с известным «истинным»
распределением. Используется в тестах и для самопроверки.

### 8.3. Batch TXT

Колонки: `altitude_m`, `beta_<λ> [1/(m·sr)]`, `alpha_<λ> [1/m]`,
`depolarization_<λ>` (опционально). Заголовок обязателен, `#` —
комментарий. Пустые высоты пропускаются (`--batch-thin N` оставляет
каждую N-ю).

### 8.4. Таблицы сечений

Каталог `bases/<type>/<mre>/<mim>/data.txt` со столбцами:

```
x  Cext  Cback  S11  S22
```

где `x = 2πr/λ` (безразмерный размер). Конвенция `Cback` — `4π`
(sphere/spheroid) или `dσ/dΩ` (agglomerate); выбирается автоматически
по семейству (`--table-cback auto`), можно переопределить
(`--table-cback dsigma|4pi`).

Встроенные семейства: `sphere`, `spheroid`, `agglomerate`,
`agglomerate-cs` (компилируются в бинарь). Внешние — через
`--tables DIR` или `CSOLVE_BASES`.

---

## 9. Выходные данные

### 9.1. Консольный отчёт

```
=== Solution ensemble (scan over m, r0, r1) ===
rank             m  degree    r0, um    r1, um      gamma       Err
   1  1.450 -0.005j       1    0.1225         3          0   0.00000 <--
   ...
mean refractive index (over 6 best): m = 1.450-0.005j

=== Distribution function (dV/dln r) over the best solutions ===
key points (full grid - in --json, if requested):
      r, um         mean        lower        upper  um3/cm3
       0.05    -0.000206            0            0
    0.09893        1.808            0            0
    ...
=== Moments (over 6 best solutions) ===
r_eff=0.1964  V=2.5e-12  N=1.2e3  S=4.8e-6  ssa=0.85
```

### 9.2. Файлы результатов

При `--out DIR`:

- `result.json` — полный результат в JSON-формате, совместимом с Go-версией;
- `result.svg` — график распределения;
- `result_alpha.svg`, `result_beta.svg` — спектры;
- `result_lidar.svg` — лидарное отношение;
- `result_depol.svg` — деполяризация;
- `report.docx` или `report.odt` — полный отчёт (если `--report`).

### 9.3. Batch-выход

- `dist_<H>.txt` — распределение на каждой высоте;
- `moments.txt` — таблица моментов (`r_eff`, `V`, `N`, `S`);
- `refractive.txt` — восстановленный `m`;
- `errors.txt` — невязки по каналам;
- `delpol.txt` — δ_l по высотам;
- `lidar_ratios.txt` — `S(alt)`;
- `sphere_fraction.txt` — `sfrac(alt)`;
- сводные графики (`distributions.svg`, `moments.svg`, …).

### 9.4. Графики

Собственный header-only SVG-рендерер (Signalsmith plot) — без внешних
зависимостей и без растровых бэкендов. Оси OX/OY с засечками внутрь,
сетка пунктиром (major) и точками (minor), утолщённые огибающие и
приглушённые единичные решения, маркеры на вертикальных профилях.
Подписи выводятся с `δ_a`, `σ`, `µm`, подстрочными (`_{...}`) и
надстрочными (`^{...}`) индексами.

При `--plot-format pdf|png` формат принудительно переключается на
SVG с предупреждением (для PDF/PNG используйте внешний конвертер).

---

## 10. Опции командной строки

Полный список — в `cli/usage.cpp`. Основные группы:

### Вход и таблицы

```
--data FILE                JSON измерений
--batch FILE               TXT-профиль для пакетного режима
--tables DIR               каталог таблиц (по умолчанию — встроенные)
--type TYPE                sphere|spheroid|agglomerate|agglomerate-cs|
                           sphere+spheroid|sphere+agglomerate
--table-cback MODE         auto|dsigma|4pi
--table-extrapolate        разрешить экстраполяцию таблиц за x-диапазон
--table-ref-wl UMM         опорная длина волны для нормировки (мкм)
```

### Метод, окна и базис

```
--method METHOD            monotone|spline (по умолчанию monotone)
--degree N                 1..4 (по умолчанию 1)
--n-basis N                размер B-сплайн базиса (по умолчанию 7)
--v-bins N                 число бинов гистограммы (0 = авто)
--kernel-order N           1..4 (по умолчанию 3 = объём)
--reg-order N              0|1|2 (порядок регуляризации)
--r0-min/max, --nr0        нижняя граница r и число точек
--r1-min/max, --nr1        верхняя граница r и число точек
--min-ratio R              r1/r0 ≥ R (по умолчанию 4)
--solver SOLVER            svd|chol|qr (по умолчанию chol)
```

### Сканирование показателя преломления

```
--nmim N                   сгустить Im-сетку до N точек
--mim-step V               лог-шаг V > 1 по Im (взаимоисключает --nmim)
```

### Выбор γ

```
--gamma-select MODE        fixed|cv|err
--gamma-rel V              доля ||A|| для fixed (по умолчанию 0.1)
--gamma-min/max, --ngamma  сетка γ для cv/err
```

### Деполяризация и спектры

```
--depol-ratio-cons MODE    func|rank|off
--depol-ratio-w W          вес ограничения δ_l
--spectra MODE             off|on
--spectrum-points N        число точек на длину волны
--spectrum-wl-min/max      диапазон длин волн (нм)
```

### Смесь `sphere+...`

```
--sphere-frac V            фиксированная доля сфер (0..1)
--sfrac-min/max, --n-sfrac сетка сканирования sfrac
```

### Пакетный режим

```
--batch-thin N             оставить каждую N-ю высоту
--lidar-ratio-cons V       допуск гладкости S по высоте
```

### Вывод и графики

```
--out DIR                  каталог для файлов результатов
--no-plot                  не рисовать графики
--plot-format FMT          svg (другие значения переключают на svg + warn)
--plot-font-size N         размер шрифта подписей
--plot-best-limit N        лимит показанных кривых ансамбля
--report FMT               docx|odt — собрать отчёт
```

### Прочее

```
--jobs N                   потоки (0 = авто, CSOLVE_JOBS)
--nonneg / --no-nonneg     неотрицательность решения
--no-smooth                отключить сглаживание
--smooth-lam V             коэффициент сглаживания
--r-split V                порог разделения мод
--modes-kind KIND          stat|fit — способ оценки мод
--absolute                 абсолютные (не относительные) значения
--dx-max V                 максимальный шаг x в таблицах
--quad-order N             порядок квадратурных формул Гаусса–Лежандра
--log-span V               максимальный шаг ln r в базисе
```

---

## 11. Параллелизм и детерминизм

### 11.1. Модель

**Один уровень параллелизма** — только на самых дорогих независимых
циклах. Внешняя оркестрация (фазы, высоты batch, вывод файлов)
последовательная, чтобы исключить oversubscription и сохранить порядок
вывода.

Параллелизуются:

- `designBuild` (`src/design.cpp`) — по `nM·nW` блокам; каждый блок
  считает локальную `A_b` и пишет в свой слот `A/s0/cond`;
- `scanVariants` (`src/inverse.cpp`) — по `t = im·nW + iw`; внутри —
  последовательный подбор γ.

### 11.2. `parallelFor` (`src/parallel.hpp`)

- Динамическое распределение через `std::atomic<int>::fetch_add` —
  итерации разной стоимости (fixed vs `cv`) балансируются автоматически.
- Число потоков: `nth = clamp(jobs, 1, n)`; при `nth == 1` всё
  выполняется inline на вызывающем потоке (нужно для тестов и отладки).
- **Исключения**: первый `std::exception_ptr` запоминается, остальные
  воркеры останавливаются флагом; после `join` он пробрасывается в
  вызывающий поток.
- **Отмена**: `CancelToken` (атомарный флаг) проверяется на границе
  каждой итерации; после `join` при отмене бросается `RunCancelled`.
- **Прогресс**: счётчик завершённых задач, троттлинг (~200 отчётов) и
  мьютекс, поэтому колбэк можно вызывать из воркеров; доля монотонна.
- **Стек воркеров**: на POSIX — `pthread` со стеком 8 МБ (SVD по
  стековым `Mat` требует больше дефолтных 512 КБ). На Windows —
  `std::thread` (стандартный стек).

### 11.3. Детерминизм

Общих накопителей и редукций нет: каждая итерация полностью независима
и пишет в собственный индекс. Сортировка решений выполняется после
цикла и стабильна. Итог **бит-в-бит** совпадает при `--jobs 1` и
`--jobs N` (проверено сравнением JSON). Арифметика каждой итерации
идентична последовательной версии.

### 11.4. Потокобезопасность

- `Mat` / `Vec` — локальные для итерации, без общей памяти.
- `Eigen::JacobiSVD` — без глобального состояния.
- `Spline::evalHint` — `const`, мутирует только локальный `hint`.
- `Console` — защищён мьютексом (для вызовов из воркеров).

**Не** потокобезопасны (не вызываются из воркеров):

- `TableSource::get` — мутирует кэш;
- захват `Console` в GUI идёт через потокобезопасный `LogStream`.

---

## 12. Тестирование

### 12.1. Запуск

```bash
ctest --test-dir build --output-on-failure
# или напрямую:
./build/csolve_tests --list
./build/csolve_tests Ensembl
```

### 12.2. Состав тестов (~136 шт.)

| Группа | Что проверяется |
|---|---|
| `Basis`, `Monotone`, `Spline`, `NNLS` | ядро численных методов |
| `Tables`, `TablesSource`, `Embedded` | разбор таблиц, встроенный CSB1, embedded-блок |
| `Design`, `Kernels` | матрицы дизайна, порядки ядра |
| `Depol`, `DepolProj` | проекции `S11/S22`, `δ_l` |
| `Spectra` | спектры `α/β/S/δ_l` |
| `Mixture`, `MixtureOverlap` | нормировка смеси, билинейная интерполяция по `(mRe, mIm)` |
| `Accuracy`, `AccuracyStats` | статистическая валидация EARLINET, кейсы A/B/C, шум 5%/15% |
| `CLI` | консольный интерфейс, JSON I/O |
| `Batch` | пакетный режим, лидарное ограничение |
| `Report` | `.docx/.odt` (ZIP, XML, SVG) |
| `WebUI`, `WorkspaceJSON` | round-trip JSON, batch-текста, настроек |
| `Ensemble`, `Solutions` | ансамбль решений, JSON-результат |
| `CompareArtifacts` | золотые тексты консольных отчётов |
| `Layers` | статический анализатор слоёв (`tools/check_layers.py`) |

### 12.3. Детерминизм

Тесты вызывают ядро с `jobs = 1` по умолчанию (детерминизм, отладка).
Многопоточный путь проверяется через `computeRun` (авто-`jobs`) и
сравнением `--jobs 1` vs `--jobs N`.

### 12.4. Статистическая валидация

`docs/retrieval-accuracy.md` описывает протокол EARLINET: кейсы
A (мелкомодальный дым), B (городской аэрозоль), C (бимодальный);
шум 5 % для β и 15 % для α; 20 реализаций; ошибки по `r_eff`, `V`,
`N`, `S`, `m` сопоставлены с неопределённостями EARLINET.

Кросс-платформенные допуски `AccuracyStats_*` намеренно расширены
для GCC-платформ (Linux/Windows): суммирование в Eigen/Cholesky
идёт в порядке, зависящем от платформы, что даёт +1–7 pp на
`r_eff`. Пост-мортем — `docs/HOTFIX_v1.3.2_ACCURACY_CEILINGS.md`.

---

## 13. Структура проекта

```
include/csolve/<layer>/<name>.hpp   публичный API слоя (только shim-ы в src)
src/                                приватные исходники ядра
app/                                общий прикладной слой (CLI/GUI/web общий)
cli/                                адаптер CLI → csolve::app::runMain
gui/                                Dear ImGui + ImPlot визуализация
webui/                              HTTP-сервер + Vue UI + Web Worker
bases/                              таблицы сечений (mkbase data.txt)
tests/                              unit + сквозные тесты (csolve_tests)
tools/                              утилиты (embed_tables, mie-validation, …)
docs/                               документация
.github/workflows/                  CI (linux/win/mac release + wasm-pages)
cmake/                              модули CMake
third_party/                        eigen, imgui, fonts, signalsmith-plot
```

### Слои после рефакторинга `core/UI`

| CMake target | Исходники | Что внутри |
|---|---|---|
| `csolve_core` | `src/` (вычисления) | `computeRun`, `RunRequest`/`RunResult`, `BatchInput`/`BatchResult`, `MeasurementInput`, `Profile`, `CancelToken`, `RunReporter`/`ProgressFn` |
| `csolve_data` | `src/batch_io.*`, `src/json_value.*`, `src/parse_*.*` | парсеры/писатели JSON, batch-текста, workspace JSON |
| `csolve_render` | `src/plot*.`, `src/report*.`, `src/batch_report.*` | безголовый рендер SVG / `.docx` / `.odt` |
| `csolve_app` | `app/*`, `gui/settings.cpp` | `RunController`/`LogBuffer`, `policy`, `export_service`, `view_models`, `batch_run`, `workspace_json` |
| `csolve_cli` | `cli/*` | адаптер CLI |
| `csolve_gui_lib` | `gui/*` (кроме `settings.cpp`) | Dear ImGui + ImPlot |
| `csolve_webui_lib` | `webui/*` | Vue UI, HTTP-роутер, Web Worker мост |
| `csolve-wasm` | `webui/wasm_api.cpp` | Embind для Emscripten |
| `csolve-wasm-web` | target | статическая браузерная страница (`www/`) |
| `csolve-webview` | `webui/webview_*` | платформенный WebView |
| `csolve_layers` | `tools/check_layers.py` | проверка границ слоёв (включена в ctest) |

### Поток данных

```
Args / MeasurementInput / BatchInput
        ▲
        │
   workspace_json        csolve_core (computeRun / runBatchFrom)
        │                          │
        ▼                          ▼
WorkspaceState (JSON)   RunResult / BatchResult
        ▲                          │
        │                          ▼
   view_models (csolve::app::view::*)
                                   │
                                   ▼
                          JSON / SVG / .docx / .odt
```

Все UI читают лог и статус из одного места —
`csolve::app::RunController` — через `takeLogSince(since)` / `status()`.
Front-end хранит только сериализуемое `WorkspaceState`; потоковый вывод
и консольный лог централизованы.

Подробная карта — в [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

---

## 14. Расширение

### Новый метод инверсии

Реализовать в `design`/`inverse`, прокинуть `Method` в `args`.

### Новый этап конвейера

Функция + вызов в `computeRun` / `runBatch` + `Stage` для прогресса.

### Новый бэкенд вывода

По аналогии с `src/plot_internal.cpp`.

### Новый формат входа

Добавить парсер в `csolve_data` и адаптер `inputFrom*` в
`csolve::app::policy`.

### Новый формат выхода

Добавить рендерер в `csolve_render` и `export*` хелпер в
`csolve::app::export_service`.

### Новый UI

Реализовать `App` (как `gui::App`) с `csolve::app::RunController` +
`WorkspaceState`. Никаких изменений в `csolve_core`/`csolve_data` не нужно.

### Параллелизация нового цикла

Обернуть независимый цикл в `parallelFor(n, jobs, cancel, body, progress)`
при условии, что итерации не делят изменяемое состояние.

### Новый заголовок модели

Добавить в `src/<layer>/` и сделать тонкий shim в
`include/csolve/<layer>/<name>.hpp`. После этого заголовок виден только
через `csolve/<layer>/...`; `src/<layer>/` остаётся `PRIVATE` в CMake,
так что фронтенд не сможет втянуть его через относительный путь.

---

## 15. Известные ограничения

- **`--tui`** не переносился (есть GUI).
- **Растровый/PDF-вывод** графиков не поддерживается — внутренний
  бэкенд рисует только SVG; для PDF/PNG используйте внешний конвертер.
- **Сжатые таблицы `.gz`** не читаются — только несжатый `data.txt`.
- **MSVC** не тестируется в CI (только Linux MinGW). Теоретически
  должен работать с C++23, но без регулярной проверки.
- **Wayland** в GUI отключён — поддерживается только X11.
- **Потолки `AccuracyStats_*`** намеренно расширены на GCC-платформах
  (см. v1.3.2 / `docs/HOTFIX_v1.3.2_ACCURACY_CEILINGS.md`); это маскирует
  реальный FP-drift после билинейной интерполяции по `(mRe, mIm)`,
  не фиксит его. Root cause (`Kahan`-суммирование / `EIGEN_DONT_VECTORIZE`
  / принудительный SVD) — в открытом follow-up.
- **Transient `ERR_CONNECTION_RESET`** на WASM Pages после CI-деплоя —
  Fastly edge warm-up (30–120 с). Не наш service worker; клиентского
  обхода нет, кроме ожидания.
- **Service worker `coi-serviceworker.js`** на WASM-странице — критическая
  зависимость для SharedArrayBuffer на статических хостах. Пользователи
  с устаревшим SW должны DevTools → Application → Service Workers →
  Unregister после обновления до v1.3.3+.

---

## Лицензия

[GPL-3.0-or-later](LICENSE).

Copyright (C) 2026 Шмирко Константин Александрович \<kshmirko@dvo.ru\>
