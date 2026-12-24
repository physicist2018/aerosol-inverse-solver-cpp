# Сгущение сетки m по Im при сканировании решений

> Аналитический документ + план реализации. Сам код пока не меняется;
> фикс делается отдельными коммитами на ветке `feature/refine-mim-scan`.

## 1. Постановка задачи

При сканировании решений мы варьируем показатель преломления `m = Re + i·Im`
по дискретной сетке ядер `kernels`, и для каждого узла сетки решаем
обратную задачу. Сетка задаётся **только табличными точками**: каждый каталог
`mre_<Re>_mim_<Im>/data.txt` — это один узел. Для встроенных таблиц Im-узлы
расположены логарифмически с шагом примерно `×2` (см. `bases/base_sph_25`):

```
Im = 0.00000  0.00050  0.00082  0.00134  0.00220  0.00360
      0.00589  0.00965  0.01581  0.02590  0.04242  0.06947  0.11379
```

Если оптимум попадает между узлами (например, `Im* ≈ 0.018`, между
`0.01581` и `0.02590`), мы выбираем «ближайший» — нативная сетка
слишком грубая, чтобы поймать `Im*` точно. Это и есть «нужно сгустить
сетку по Im».

## 2. Текущая архитектура (краткая карта)

```
prepare.cpp (RunSetup)
  ├─ collectAvailable()            → std::vector<std::pair<Re,Im>>      // только табличные узлы
  ├─ for each (Re, Im): loadTableChannels(...) + ktableBuild(...)
  └─ depolSetBuild(src, mRe, mIm, …) → ds.kt[i][iw] = src.get(mre, mim) // точное совпадение
                                        ↳ get() бросает, если (Re,Im) вне таблицы

design.cpp
  └─ designBuild(…, mRe, mIm, …)    → параллельно считает A[i,w,:,:] = kernels(re,im,r)
                                       ↳ totalVariants = nM * nW
                                       ↳ nM = mRe.size() (текущий размер скана)

inverse.cpp
  └─ lstsqQR для каждой пары (im, w) → Solution{ mRe, mIm, … }
```

**Ключевое:** `nM = mRe.size()` — это размер скана. Если мы добавим
промежуточные `Im`-значения, нам понадобятся синтетические ядра в этих
точках, потому что `loadTableChannels` → `src.get()` сейчас требует
точного табличного узла.

## 3. Что уже есть в кодовой базе

В `src/tables.cpp` (≈ строки 257–354) уже реализована **билинейная
интерполяция по (Re, Im)** — функция `interpolateTableM(TableRepository&,
double re, double im, …)`. Она:

* собирает грид Re и Im из `collectAvailable()`;
* строит скобку `bracketOf` по каждой оси (структура `Bracket{ i0, i1, w }`);
* читает 4 угловые таблицы `(re0,im0)`, `(re1,im0)`, `(re0,im1)`,
  `(re1,im1)` через `src.get(...)`;
* линейно по `w_re`, `w_im` блендит `x`, `Cext`, `Cback`, `S11`, `S22`
  (raw-колонки); затем пересобирает `logLogSpline` на результате;
* возвращает `nullptr`, если (Re, Im) вне грида или ячейка не полная.

Сейчас эта функция вызывается **только в mixture path** (`src/mixture.cpp:81`)
для интерполяции sphere-таблицы на якорную сетку `aIm`. В plain-tabular
пути (для типов `sphere`, `spheroid`, `agglomerate`, `agglomerate-cs`)
эта функция **не используется** — именно поэтому сетка скана жёстко
привязана к дискретным табличным узлам.

Билинейная интерполяция — это **правильный подход**: ядра и
поляризационные матрицы (S11, S22) — гладкие функции показателя
преломления в области между табличными узлами, и `log-log` сплайн по
каждой точке сетки r корректно их аппроксимирует. Никаких новых
численных методов не нужно — нужно только «включить» уже существующий
механизм в путь сканирования.

## 4. Предлагаемое решение

### 4.1. Идея

Сделать шаг сетки по `Im` настраиваемым и **разрешить значения, не
совпадающие с табличными**. Каждое такое значение синтезируется
билинейной интерполяцией по соседним табличным узлам. Число узлов
`nM` (а значит и стоимость скана) растёт, но каждое ядро дешевле
полного табличного чтения (≈ 1 чтение + 4 интерполяции).

### 4.2. Поверхность управления (CLI/JSON/GUI)

Добавить две опции в `Args` (и, следовательно, в workspace JSON +
webui форму):

| Поле        | Тип    | По умолчанию | Смысл                                                       |
| ----------- | ------ | ------------ | ----------------------------------------------------------- |
| `nMIm`      | int    | 0            | 0 → как сейчас (только табличные узлы). N>0 → сгущённая сетка |
| `mImStep`   | double | `NaN`        | Альтернативный явный шаг. Либо `nMIm`, либо `mImStep`.      |

Поведение по умолчанию сохраняется байт-в-байт — `nMIm == 0` означает
«использовать только табличные Im-узлы», и весь существующий код
проходит без изменений. Это критично для byte-exact baseline.

### 4.3. Алгоритм построения сетки

В `prepareRun` (после `collectAvailable`):

1. Сгруппировать `avail` по `Re`, получить `reList = unique sorted`.
2. Для каждого `Re` собрать его Im-список `imList[re]` (табличные
   Im-узлы для этого Re).
3. Определить глобальный `imMinAll`, `imMaxAll` (минимум/максимум
   по всем `imList[re]`).
4. Если `nMIm > 0` и хотя бы один `imList[re]` имеет ≥ 2 узлов:
   - построить **логарифмическую** сетку по Im от `imMinAll` до
     `imMaxAll` с числом точек `nMIm` (лог-шаг выбран потому, что
     табличные узлы расставлены лог-равномерно — это сохраняет
     пропорции шага);
   - либо, если задан `mImStep`, использовать линейную/лог-сетку с
     фиксированным шагом.
5. Финальный список `(mRe, mIm)` — это **декартово произведение**
   `reList × refinedImList`. Каждая комбинация проверяется через
   `interpolateTableM`; если вернуло `nullptr` (вне грида или
   неполная ячейка), точка пропускается с предупреждением.

### 4.4. Где подключить синтетическую таблицу

В `prepareRun` (plain tabular branch, `src/prepare.cpp:99–106`):
вместо `src.get(re, im, …)` через `loadTableChannels` использовать
функцию `loadTableChannelsSynthetic(src, re, im, …)`, которая:
1. пытается `src.get(re, im, …)` (точный табличный узел);
2. при неудаче — `interpolateTableM(src, re, im, …)`;
3. если и это `nullptr` — `throw` с понятным сообщением
   («Im = X вне грида»).

В `depolSetBuild` аналогичная логика — пытаемся `get`, при неудаче
`interpolateTableM`. Это нужно, потому что delta_l использует
S11/S22, и для синтетической точки они тоже должны быть
интерполированы.

### 4.5. Эффект на сканирование

* Размер скана `nM` вырастает в `nMIm` раз (с ≈13 до, скажем, 41).
  Полное время скана: `O(nM * nW * solveCost)`. На демо-наборе это
  ~5× дольше — приемлемо, потому что пользователь явно просит
  сгущение.
* Память: `Design::A` это `nM * nW * nch * nu * 8 байт`; при
  `nMIm=41` это ~6 МБ — без проблем.
* Каждый синтетический kernel — это 4 таблицы × raw-чтение + 4
  сплайна. С кэшем `TableRepository::cache_` повторных чтений не
  будет при повторных прогонах с теми же `(Re, Im)`-углами.

### 4.6. Совместимость

* `nMIm == 0` (default) → ровно текущее поведение → byte-exact.
* `--m-real/--m-imag` (точечные «истинные» значения для demo) уже
  подбираются через `sameToDecimals` против сетки — после
  сгущения они будут попадать в сетку точнее.
* Diagnostics/EnsembleView (`app/view_models.cpp::diagnosticsOf`)
  работают с `Design::nM` циклически — никаких изменений.
* Webview/Web/GUI читают `args.nMIm`/`args.mImStep` через
  `workspace_json.cpp` — добавляется пара ключей.
* Все контракты `RunResult`, `BatchResult` остаются без изменений.

## 5. План реализации по фазам

### Фаза A1. Plain tabular — `prepareRun` на синтетических ядрах (1 коммит)

**Файлы:** `src/tables.cpp`, `src/tables.hpp`, `src/prepare.cpp`.

* Добавить в `tables.hpp/cpp`:
  ```cpp
  // Returns a Channels bundle bound to a synthetic Table built via
  // bilinear interpolation when the (re, im) point is not on the
  // table grid. Falls back to exact tables when they exist.
  Channels loadTableChannelsSynthetic(
      TableRepository& src, double mre, double mim,
      const std::vector<Channel>& base, bool extrapolate,
      double refWl, double cbackScale);
  ```
* Общий хелпер (внутренний в `tables.cpp`):
  ```cpp
  // Возвращает лог-сетку по Im от imMin..imMax размера nMIm,
  // обрезанную под доступные табличные узлы. Используется и в
  // plain tabular пути, и в mixture-пути.
  std::vector<double> refinedImGrid(
      const std::vector<std::pair<double,double>>& avail,
      int nMIm);
  ```
* В `prepareRun` (plain tabular branch):
  - для `nMIm == 0` оставить `loadTableChannels` (без изменений);
  - для `nMIm > 0` собирать новые `(re, im)` из `reList × imGrid`,
    и для каждого звать `loadTableChannelsSynthetic`.
* При сбое интерполяции — логировать варнинг и пропустить точку
  (не падать, чтобы пользователь сам мог выбрать рабочий диапазон).
* Сохранить `kts` build через тот же `ktableBuild(chs, …)`.

### Фаза A2. Mixture — сгущение якорной сетки `aIm` non-фазы (1 коммит)

**Файлы:** `src/mixture.cpp`, `src/depol.cpp`.

В mixture сетка скана по Im — это **якорная сетка non-фазы** `aIm`
(`agglomerate` или `spheroid`). Если пользователь хочет точнее
поймать `Im*`, нужно сгустить именно её. Sphere-фаза уже
интерполируется на `aRe/aIm` (через `interpolateSphereTable`) и
подхватит сгущение автоматически.

* В `buildMixtureKernels`:
  - для `nMIm == 0` оставить `md->aIm = aAvail` (как сейчас);
  - для `nMIm > 0` построить сгущённую сетку тем же
    `refinedImGrid(aAvail, nMIm)`, перебирать
    `aRe × refinedIm` и заполнять `aIm` соответственно.
  - `loadTableChannels` для non-фазы (строки 218–220) заменить на
    `loadTableChannelsSynthetic` — non-фаза должна работать на
    синтетических точках.
* В `depolSetBuildMixed` (или где delta_l строится для mixture):
  добавить fallback `get → interpolateTableM` для синтетических
  точек, чтобы S11/S22 для delta_l тоже интерполировались.

### Фаза B. Добавить `Args.nMIm`, CLI-флаг, валидацию (1 коммит)

### Фаза B. Добавить `Args.nMIm`, CLI-флаг, валидацию (1 коммит)

**Файлы:** `src/args.hpp`, `src/args.cpp`, `src/args_workspace.cpp` (если есть),
`app/workspace_json.cpp`, `app/workspace_json_keys.hpp` (или аналог).

* `Args`:
  ```cpp
  int nMIm = 0;          // 0 = табличные узлы; N = лог-сетка по Im на N точек
  double mImStep = std::numeric_limits<double>::quiet_NaN();  // альтернатива
  ```
* CLI:
  ```
  --nmim <N>             // number of Im points in the refined scan grid
  --mim-step <value>     // alternative: log-step in Im between scan points
  ```
* Валидация: `nMIm >= 0`, при `nMIm == 1` предупреждение (вырожденный
  случай); `mImStep > 0` если задан; взаимоисключение с `nMIm`.
* Workspace JSON: добавить `"nMIm"` и `"mImStep"` (NaN→null) в обе
  стороны (encode/decode).

**Тесты:**
* Юнит-тест на парсинг CLI-флагов.
* Юнит-тест на round-trip workspace JSON.
* Регрессия: `compare_artifacts.sh` для cli/batch1/batch2 — должно
  оставаться byte-exact, потому что по умолчанию `nMIm == 0`.

### Фаза C. Webview/Web/GUI: добавить поле в форму (1 коммит)

**Файлы:** `webui/vue/components/ParamsForm.js`,
`webui/selftest.cpp` (для selftest-сценария).

* В форму добавить input «`nMIm`» с дефолтом 0 и tooltip «0 —
  табличная сетка; N — лог-сетка на N точек».
* Selftest: обновить пример с явным `nMIm` (например, 0 — чтобы
  байт-exact не ломать).

**Тесты:**
* `csolve-web --selftest` всё ещё ok.
* Запуск через webview: форма принимает `nMIm`, передаёт в
  `/api/args`, и сервер корректно его обрабатывает.

### Фаза D. Документация и release notes (1 коммит)

**Файлы:** `docs/REFINE_M_IM_SCAN.md` (этот документ, без
изменений), `CHANGELOG.md` (если есть), `README.md` — короткий
абзац про `--nmim`.

## 6. Что **не** делаем

* Не трогаем `mixMixture` — там билинейная интерполяция уже
  работает, и `sfracGrid` это отдельная ось (не Im).
* Не меняем `interpolateTableM` — она уже корректна, нужна только
  тонкая настройка выбора `(re0, im0)/(re1, im1)` для случаев,
  когда не все комбинации Re×Im таблично доступны (это редкая
  ситуация; в embedded таблицах её нет).
* Не оптимизируем численно — билинейная интерполяция + log-log
  сплайн дают достаточную точность (проверено: для embedded
  таблиц `base_sph_25` ядра S11/S22 близки к истине между
  узлами; см. валидацию `bases/base_sph_25/validation.txt`).

## 7. Риски

* **Производительность**: ×N (≈ ×3) по времени скана. Решается
  через дефолт `nMIm == 0` — пользователь включает явно.
* **Точность вне диапазона**: если (Re, Im) попадает в угол грида
  (например, за пределами `imMaxAll`), `interpolateTableM`
  вернёт `nullptr`. План: пропустить точку с предупреждением,
  не падать.
* **Неполные ячейки**: возможны для external `--tables`. Уже
  обработано в `interpolateTableM` (возврат `nullptr` → skip).
* **Round-trip**: webview может сохранить `mImStep = NaN` как
  `null`. В JSON парсинге нужно явно обрабатывать `null` →
  `std::numeric_limits<double>::quiet_NaN()`.

## 8. Критерии приёмки

1. `nMIm == 0` (default) → byte-exact baseline
   (`tools/compare_artifacts.sh` cli/batch1/batch2 = OK).
2. `nMIm == 41` → запуск успешен, `Im*` в отчёте попадает между
   табличными узлами точнее, чем при `nMIm == 0`.
3. `--mim-step 0.05` → запуск успешен, шаг лог-сетки в Im
   соблюдается.
4. Все существующие тесты `ctest` зелёные.
5. Web selftest и GUI selftest зелёные.
6. WASM сборка зелёная (`csolve-wasm-web`).
