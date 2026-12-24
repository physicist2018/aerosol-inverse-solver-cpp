# План распараллеливания `aerosol-inverse-solver-cpp`

> Оба «горячих» цикла — `designBuild` (сборка матриц `A`) и `scanVariants`
> (перебор решений) — это классический *embarrassingly parallel* по индексу
> `(im, iw)`: каждая итерация пишет в свой слот выходного массива и не имеет
> общих накопителей. Их можно распараллелить почти без изменения арифметики,
> сохранив бит-в-бит детерминизм. Сложности — не в математике, а в
> инфраструктуре: потокобезопасный прогресс/отмена, отсутствие вложенного
> параллелизма и `TableRepository::get`, который мутирует кеш.

---

## 1. Карта горячих точек (по коду)

| Где | Что делает | Почему дорого | Параллелизм |
|---|---|---|---|
| `src/design.cpp:84-129` (`designBuild`) | `nM × nW` блоков: сборка `Ab` (`src/design.cpp:101-118`) + `svdNormCond(Ab)` (`:119`) | сборка `O(nch·nodes·nu)` + SVD на каждый блок | по `(im, w)` |
| `src/inverse.cpp:260-343` (`scanVariants`) | `nM·nW` решений; при `CV` — `ngamma` SVD/NNLS на каждое (`:277-299`) | `nM·nW·ngamma` решателей СЛАУ | по `t` (и опц. по `gamma`) |
| `src/depol.cpp:208-237` (`depolProjBuild`) | проецирование S11/S22 по `(im, w)` | та же структура, что у `designBuild` | по `(im, w)` |
| `src/batch.cpp:1191-1213`, `:1249-1273` | цикл по высотам → `scanVariants` + `emitProfile` | `nAlt ×` перебор | внешний цикл оставить **последовательным** |
| `src/prepare.cpp:134-140` | `ktableBuild` по `m` | построение сплайнов | опционально по `m` (осторожно, см. §6) |
| `src/run.cpp:36-54`, `src/service.cpp` | оркестрация | — | не параллелим |

Ключевое: `--jobs` уже парсится (`src/args.cpp:408-414`, `src/args.hpp:55`,
`src/args.cpp:107-111` — «accepted for compatibility»), но **нигде не
используется**. Его и надо «оживить».

---

## 2. Базовый принцип: один уровень параллелизма

```
prepareRun: загрузка таблиц  -> (опц.) parallelFor по m
designBuild: сборка A        -> parallelFor по nM*nW
scanVariants: перебор        -> parallelFor по nM*nW
emitProfile / plot / report  -> последовательно
```

Правила:
- **Параллелится только самый внутренний крупный цикл**, внешняя оркестрация
  (фазы, высоты в batch) — однопоточная. Это исключает oversubscription и
  сохраняет порядок вывода/файлов.
- `jobs` вычисляется один раз за запуск и прокидывается вниз аргументом.
- Если `nM·nW` мало (меньше числа потоков), а `ngamma` велико — добавить
  второй ось `(t, gamma)` (см. §5.2), но не раньше, чем понадобится.

---

## 3. Инфраструктура (новый `src/parallel.hpp`)

`std::execution::par` **не подходит**: на macOS Apple libc++ не поставляет
PSTL, а libstdc++ требует TBB. Делаем свой маленький `parallelFor` на
`std::thread`/`std::jthread` — переносимо и контролируемо.

```cpp
// src/parallel.hpp
namespace csolve {
int resolveJobs(int requested);              // jobs>0 | CSOLVE_JOBS | hw
void parallelFor(int n, int jobs, const CancelToken* cancel,
                 const std::function<void(int)>& body,
                 const FractionFn& progress = {}, double f0 = 0.0, double f1 = 1.0);
}
```

Реализация: динамическое распределение индексов через атомарный счётчик
(важно, т.к. стоимость итераций разная: `Fixed` vs `CV`), захват первого
`exception_ptr`, проверка `CancelToken` на каждой итерации, троттлинг и
сериализация вызовов `progress`.

Дополнительно:
- `Console` (`src/console.cpp:38-62`) трогает `std::ostream`/`std::ostringstream`
  без синхронизации → добавить `mutable std::mutex` и брать его в
  `printf/print/warnf/phase`.
- `CMakeLists.txt`: `find_package(Threads REQUIRED)` +
  `target_link_libraries(csolve_core PUBLIC Threads::Threads)`.
- Help: `--jobs N` → «0 = авто (по числу ядер)».

---

## 4. Параллелизация `designBuild` (сборка матриц)

Тело итерации (`src/design.cpp:84-129`) уже изолировано: локальные `Mat Ab`,
`std::vector<double> logr`; чтение `kts[im]`, `d.geom[w]` — **const**;
`evalHint(..., hint)` — `const`, мутирует только локальный `hint`; запись
`d.s0`, `d.cond`, `d.A[off..]` — **непересекающиеся** слоты.

```cpp
const int total = d.nM * d.nW;
parallelFor(total, jobs, cancel, [&](int idx) {
    const int im = idx / d.nW, w = idx % d.nW;
    /* ровно текущее тело (design.cpp:89-127) */
}, progress, 0.0, 1.0);
```

Нюансы:
- `d.A` — общий `std::vector`, но записи по непересекающимся смещениям
  (размер фиксирован заранее, реаллокации нет) — безопасно.
- False sharing на `d.s0/d.cond` пренебрежим (блок считается миллисекунды).
- `jobs` добавить в сигнатуру с дефолтом `= 1`, чтобы юнит-тесты остались
  однопоточными и детерминированными.

---

## 5. Параллелизация `scanVariants` (перебор решений)

### 5.1. По `t = im·nW + iw` (основной вариант)

Тело (`src/inverse.cpp:260-343`) изолировано: `A` копируется из
`d.block(im, iw)` (const); `dc->rows(...)` — const; пишет только `out.sol[t]`.

```cpp
parallelFor(total, jobs, cancel, [&](int t) {
    const int im = t / nw, iw = t % nw;
    /* ровно текущее тело inverse.cpp:264-342 */
}, progress, 0.0, 1.0);
```

- `sortSolutions(out.sol)` (`:346`) — **после** цикла, однопоточно →
  детерминизм сохраняется.
- Аллокации `so.C/gFit/cAbs` на итерацию из многих потоков могут давать
  contention в `malloc`; обычно незаметно (размеры однородны).

### 5.2. Второй вариант — по `(t, gamma)` (только если `nM·nW < #потоков`)

При `CV` каждое `t` делает `ngamma` решателей. Если окон мало, а `ngamma`
велико — распараллелить `(t, g)`, затем `argmin` по `t`. Только по
результатам профиля, не в первой версии.

---

## 6. `depolProjBuild` и `prepareRun`

**`depolProjBuild` (`src/depol.cpp:208-237`)** — та же схема `(im, w)`, записи
в `p.a11[k][base..]`, `p.a22[k][base..]` непересекающиеся → тот же `parallelFor`.

**`prepareRun` (`src/prepare.cpp:134-140`)** — осторожно:
- `TableRepository::get` (`src/tables.cpp:431-467`) **мутирует `cache_`** и
  `warnedDx_`, а `Table` имеет `mutable sClampWarned/specClampWarned`
  (`src/tables.hpp:30-31`) → `loadTableChannels` **не потокобезопасен**.
- Безопасный путь: сначала последовательно прогреть кеш, затем параллельно
  строить `ktableBuild` (только читает `Spline` — const).
- Основной выигрыш всё равно в §4–5.

---

## 7. Batch-режим (`src/batch.cpp`)

**Не** делать вложенный параллелизм. Циклы по высотам (`:1191-1213`,
`:1249-1273`) последовательные и вызывают параллельный `scanVariants`:
- `designBuild` один раз (`:1137`) — параллелится;
- на каждую высоту `scanVariants` — параллелится;
- `emitProfile`/графики/`met`/`altitudeOut` — последовательно.

---

## 8. Детерминизм, отмена, прогресс, аудит потокобезопасности

- **Детерминизм:** нет общих накопителей/редукций; каждая итерация пишет в
  свой слот; порядок сортировки фиксирован → результат бит-в-бит как при
  `jobs=1`. Закрепить тестом.
- **Отмена:** `CancelToken` — `std::atomic`; `parallelFor` проверяет флаг и
  после `join` бросает `RunCancelled`.
- **Прогресс:** GUI-колбэк уже берёт свой `progressMu_`; `parallelFor`
  троттлит (≤~200 отчётов) и сериализует; доля монотонна.
- **Аудит:**
  - `Mat`/`Vec` — стековые bounded типы (`src/common.hpp:31-34`) → локальные ✔
  - `Eigen::JacobiSVD` — без глобального состояния ✔
  - `evalHint` — const с локальным hint ✔
  - **Не потокобезопасно:** `Console` (чиним мьютексом), `TableRepository::get`
    (не параллелим), mutable-варнинги `Table`.

---

## 9. Пошаговый план внедрения

| Фаза | Изменения | Файлы |
|---|---|---|
| **0** | Замерить baseline (`CSOLVE_TIME=1`, `/usr/bin/time`) | — |
| **1** | `resolveJobs`, `parallelFor`, мьютекс `Console`, `Threads::Threads`, help `--jobs` | `src/parallel.hpp` (new), `src/console.*`, `CMakeLists.txt`, `src/args.cpp` |
| **2** | Параллельный `designBuild` (+ `jobs` в сигнатуру/вызовы) | `src/design.*`, `src/batch.cpp`, `src/service.cpp` |
| **3** | Параллельный `scanVariants` | `src/inverse.*`, `src/batch.cpp`, `src/service.cpp` |
| **4** | Параллельный `depolProjBuild`; опц. `ktableBuild` по `m` | `src/depol.cpp`, `src/prepare.cpp` |
| **5** | Тесты + TSan + бенчмарки | `tests/`, `CMakeLists.txt` |

---

## 10. Сопутствующие оптимизации

1. Сборка блока через GEMM (`Ab = K · diag(w) · B`) вместо тройного цикла.
2. Хойстинг `std::exp(evalHint(...))`, если геометрия совпадает.
3. Память: `d.A` может быть сотни МБ — при больших сетках упираемся в
   bandwidth (естественный Amdahl-limit).
4. `svdNormCond` — если нужен только `s0`, считать лишь `σ_max`.

---

## 11. Валидация

1. **Детерминизм:** `--jobs 1` vs `--jobs 8` → побайтовое сравнение
   `--json`/текстовых выходов.
2. **Юнит-тест** `tests/test_parallel.cpp`: `parallelFor`, отмена,
   проброс исключения; `designBuild`/`scanVariants` при `jobs=1`/`jobs=4`
   идентичны.
3. **TSan:** `-fsanitize=thread`, короткий прогон.
4. **Бенчмарк:** `CSOLVE_TIME=1`, отдельно design и scan; масштабирование.
5. Существующий `csolve_tests` (там `jobs=1`).

---

## 12. Риски

- Аллокатор `malloc` при тысячах мелких векторов в потоках.
- `TableRepository::get` не потокобезопасен — не звать из воркеров.
- `Console` — мьютекс обязателен.
- Nested parallelism — строго один уровень.
- False sharing на атомарном счётчике при очень мелких итерациях → батчинг.
- Спавн потоков на вызов; при batch с сотнями высот — постоянный пул.
