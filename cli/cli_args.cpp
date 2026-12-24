// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "cli_args.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <stdexcept>

namespace csolve {

std::string usageText() {
  return R"(aerosol-inverse-solver-cpp - восстановление распределения частиц по
размерам по данным лидарных измерений (порт на C++/Eigen)

Использование: aerosol-inverse-solver-cpp [опции]

Вход:
  --data FILE                  измерения JSON (обратное рассеяние / ослабление)
  --tables DIR                 внешние таблицы: DIR/mre_*_mim_*/data.txt
  --type NAME                  встроенный набор: sphere|spheroid|agglomerate|
                               agglomerate-cs|sphere+spheroid|
                               sphere+agglomerate
  --table-ref-lambda-um V      опорная длина волны таблиц (по умолчанию 2*pi)
  --table-cback auto|dsigma|4pi соглашение о C_back (по умолчанию auto:
                               по семейству)
  --table-extrapolate          разрешить x за пределами таблицы

Метод:
  --method monotone|spline     метод инверсии (по умолчанию spline)
  --degree N                   степень B-сплайна (spline, 1..4)
  --n-basis N                  базисных функций в окне (spline, по умолчанию 7)
  --v-bins N                   бинов монотонной инверсии в окне, 0 = авто
  --reg-order N                порядок регуляризатора гладкости 0..2
                               (по умолчанию 2)
  --solver svd|chol|qr         решатель СЛАУ для окон (по умолчанию chol);
                               chol = нормальные уравнения + Холецкий, qr = QR
                               с выбором столбцов; при вырождении оба падают
                               обратно на SVD
  --kernel-order N             решать для dN/dS/dV/d(r^4N) на dln r (1..4)
  --r0-min/--r0-max V          начало окна сканирования (мкм)
  --nr0 N
  --r1-min/--r1-max V          конец окна сканирования (мкм)
  --nr1 N
  --min-ratio V                требовать r1 >= min-ratio * r0 (по умолчанию 4)
  --best V                     количество (или доля при <1) лучших решений
                               (по умолчанию 50)

Регуляризация:
  --gamma-select fixed|cv|err  выбор gamma (по умолчанию fixed)
  --gamma-rel V                gamma = gamma-rel * ||A|| (по умолчанию 0.1)
  --gamma-min/--gamma-max E    диапазон сканирования log10 gamma
  --ngamma N
  --nonneg / --no-nonneg       неотрицательное решение
  --absolute                   абсолютные (невзвешенные) невязки

Деполяризация и спектры:
  --depol-ratio-cons           использовать измеренный delta_l (по умолчанию вкл)
  --no-depol-ratio-cons
  --depol-ratio-w V            вес ограничения (по умолчанию 0.001)
  --depol-ratio-mode func|rank ограничение в функционале или при ранжировании
  --spectra / --no-spectra     вычислять альфа(лямбда), бета(лямбда), S, delta_l
  --spectrum-points N          точек сетки спектра (по умолчанию 40)
  --spectrum-wl-min/--spectrum-wl-max NM  диапазон спектра, нм

Смесь (--type sphere+...):
  --sphere-frac V              фиксированная доля сфер (по концентрации)
  --sfrac-min/--sfrac-max V    диапазон сканирования доли сфер
  --n-sfrac N                  число сканируемых долей

Batch:
  --batch FILE                 batch-профиль TXT
  --batch-out-dir DIR          каталог результатов (по умолчанию: каталог
                               batch-файла)
  --batch-thin V               окно усреднения по высоте, м (по умолчанию 300,
                               0 = выкл)
  --lidar-ratio-cons           сглаживать S = alpha/beta по высоте
  --lidar-ratio-w V            вес (по умолчанию 1)
  --lidar-ratio-iter N         итераций (по умолчанию 5)

Вывод:
  --json FILE                  записать результат JSON
  --out FILE                   файл графика (по умолчанию result.<ext>)
  --out-dir DIR                каталог для относительных путей вывода
  --plot-format pdf|png|svg    формат графика (по умолчанию svg; рендерится
                               только svg, pdf/png переключаются на svg с
                               предупреждением)
  --plot-font-size V           размер шрифта графика (по умолчанию 12)
  --plot-best-limit N          максимум кривых лучших решений (0 = все)
  --no-plot                    отключить графики
  --report FILE                записать отчёт .docx/.odt (графики становятся
                               svg)
  --nr-out N                   точек радиуса на выходе (по умолчанию 25)
  --smooth-lam V               lambda сглаживающего сплайна (по умолчанию 1e-4)
  --no-smooth                  отключить сглаживание
  --r-split V                  граница мелкого/крупного режима (по умолчанию 0.5)
  --modes auto|fit|stat        оценка логнормальных мод
  --quad-order N               порядок Гаусса-Лежандра (по умолчанию 24)
  --log-span V                 максимальный подынтервал ln r (по умолчанию 0.1)
  --dx-max V                   шаг сетки ядра по x (по умолчанию 0.1)

Прочее:
  --m-real/--m-imag V          истинный показатель преломления для демо
  --nmim N                     точек в лог-сетке Im для сканирования
                               (0 = только табличные узлы, по умолчанию)
  --mim-step V                 лог-шаг Im для сканирования
                               (взаимоисключающе с --nmim)
  --noise V --seed N           шум измерений в демо
  --jobs N                     потоков-воркеров (0 = авто по числу CPU)
  --help, --version
)";
}

namespace {

[[noreturn]] void bad(const std::string& msg) { throw std::runtime_error(msg); }

int parseInt(const std::string& s, const std::string& name) {
  if (s.empty()) bad("неверное целое для --" + name);
  errno = 0;
  char* end = nullptr;
  const long v = std::strtol(s.c_str(), &end, 10);
  if (errno != 0 || end != s.c_str() + s.size())
    bad("неверное целое '" + s + "' для --" + name);
  return static_cast<int>(v);
}

double parseDoubleFlag(const std::string& s, const std::string& name) {
  if (s.empty()) bad("неверное число для --" + name);
  errno = 0;
  char* end = nullptr;
  const double v = std::strtod(s.c_str(), &end);
  if (end != s.c_str() + s.size())
    bad("неверное число '" + s + "' для --" + name);
  return v;
}

bool parseBoolFlag(const std::string& s, const std::string& name) {
  if (s == "true" || s == "1") return true;
  if (s == "false" || s == "0") return false;
  bad("неверное булево '" + s + "' для --" + name);
}

}  // namespace

Args parseArgs(const std::vector<std::string>& argv) {
  Args a;
  a.argv = argv;
  std::set<std::string> seen;
  std::set<std::string> single;
  std::vector<std::string> retired;

  auto hasValue = [&](const std::string& name, const std::string& val, bool has) {
    if (!has) bad("опция --" + name + " требует значение");
    return val;
  };

  for (std::size_t i = 0; i < argv.size(); ++i) {
    std::string tok = argv[i];
    if (tok == "-h") tok = "--help";
    if (tok.rfind("--", 0) != 0) bad("неожиданный аргумент: " + tok);

    std::string name = tok.substr(2);
    std::string val;
    bool has = false;
    if (const std::size_t eq = name.find('='); eq != std::string::npos) {
      val = name.substr(eq + 1);
      name = name.substr(0, eq);
      has = true;
    }
    auto takeValue = [&]() -> std::string {
      if (!has) {
        if (i + 1 >= argv.size()) bad("опция --" + name + " требует значение");
        val = argv[++i];
      }
      return hasValue(name, val, true);
    };
    auto takeBool = [&]() -> bool {
      return has ? parseBoolFlag(val, name) : true;
    };
    auto once = [&]() {
      if (seen.count(name)) bad("опция --" + name + " может быть задана только один раз");
      seen.insert(name);
    };
    auto onceSingle = [&]() {
      if (single.count(name)) bad("опция --" + name + " может быть задана только один раз");
      single.insert(name);
    };

    if (name == "help") {
      a.help = true;
      continue;
    }
    if (name == "version") {
      a.version = true;
      continue;
    }
    if (name == "data") {
      once();
      a.data = takeValue();
    } else if (name == "tables") {
      once();
      a.tables = takeValue();
    } else if (name == "type") {
      once();
      a.type = takeValue();
    } else if (name == "table-extrapolate") {
      once();
      a.tableExtrapolate = takeBool();
    } else if (name == "table-ref-lambda-um") {
      once();
      a.tableRefWl = parseDoubleFlag(takeValue(), name);
    } else if (name == "table-cback") {
      once();
      const std::string v = takeValue();
      if (v == "auto")
        a.tableCback = CbackConv::Auto;
      else if (v == "4pi")
        a.tableCback = CbackConv::Pi4;
      else if (v == "dsigma")
        a.tableCback = CbackConv::DSigma;
      else
        bad("опция --table-cback должна быть auto, dsigma или 4pi");
    } else if (name == "method") {
      once();
      const std::string v = takeValue();
      if (v == "monotone")
        a.method = Method::Monotone;
      else if (v == "spline")
        a.method = Method::Spline;
      else
        bad("опция --method должна быть monotone или spline");
    } else if (name == "degree") {
      onceSingle();
      a.degree = parseInt(takeValue(), name);
      if (a.degree < 1 || a.degree > 4)
        bad("опция --degree должна быть от 1 до 4");
    } else if (name == "n-basis") {
      once();
      a.nBasis = parseInt(takeValue(), name);
    } else if (name == "v-bins") {
      onceSingle();
      a.vBins = parseInt(takeValue(), name);
      if (a.vBins < 0 || a.vBins > vBinsMax)
        bad("опция --v-bins должна быть от 0 до " + std::to_string(vBinsMax));
    } else if (name == "reg-order") {
      onceSingle();
      a.regOrder = parseInt(takeValue(), name);
      if (a.regOrder < 0 || a.regOrder > 2)
        bad("опция --reg-order должна быть от 0 до 2");
    } else if (name == "solver") {
      once();
      const std::string v = takeValue();
      if (v == "svd")
        a.solver = SolveBackend::Svd;
      else if (v == "chol" || v == "cholesky")
        a.solver = SolveBackend::Cholesky;
      else if (v == "qr" || v == "colpiv" || v == "colpivqr")
        a.solver = SolveBackend::ColPivQR;
      else
        bad("опция --solver должна быть svd, chol или qr");
    } else if (name == "kernel-order") {
      onceSingle();
      a.kernelOrder = parseInt(takeValue(), name);
      if (a.kernelOrder < 1 || a.kernelOrder > 4)
        bad("опция --kernel-order должна быть от 1 до 4");
    } else if (name == "r0-min") {
      once();
      a.r0Min = parseDoubleFlag(takeValue(), name);
    } else if (name == "r0-max") {
      once();
      a.r0Max = parseDoubleFlag(takeValue(), name);
    } else if (name == "nr0") {
      once();
      a.nr0 = parseInt(takeValue(), name);
    } else if (name == "r1-min") {
      once();
      a.r1Min = parseDoubleFlag(takeValue(), name);
    } else if (name == "r1-max") {
      once();
      a.r1Max = parseDoubleFlag(takeValue(), name);
    } else if (name == "nr1") {
      once();
      a.nr1 = parseInt(takeValue(), name);
    } else if (name == "min-ratio") {
      once();
      a.minRatio = parseDoubleFlag(takeValue(), name);
    } else if (name == "best") {
      once();
      a.best = parseDoubleFlag(takeValue(), name);
    } else if (name == "gamma-select") {
      once();
      const std::string v = takeValue();
      if (v == "fixed")
        a.gammaSelect = GammaSelect::Fixed;
      else if (v == "cv")
        a.gammaSelect = GammaSelect::CV;
      else if (v == "err")
        a.gammaSelect = GammaSelect::Err;
      else
        bad("опция --gamma-select должна быть fixed, cv или err");
    } else if (name == "gamma-rel") {
      once();
      a.gammaRel = parseDoubleFlag(takeValue(), name);
    } else if (name == "gamma-min") {
      once();
      a.gammaMin = parseDoubleFlag(takeValue(), name);
    } else if (name == "gamma-max") {
      once();
      a.gammaMax = parseDoubleFlag(takeValue(), name);
    } else if (name == "ngamma") {
      once();
      a.ngamma = parseInt(takeValue(), name);
    } else if (name == "nonneg") {
      once();
      a.nonneg = takeBool();
    } else if (name == "no-nonneg") {
      once();
      a.nonneg = false;
    } else if (name == "no-zero-boundary") {
      once();
      a.noZeroBoundary = true;
    } else if (name == "no-smooth") {
      once();
      a.noSmooth = true;
    } else if (name == "smooth-lam") {
      once();
      a.smoothLam = parseDoubleFlag(takeValue(), name);
    } else if (name == "r-split") {
      once();
      a.rSplit = parseDoubleFlag(takeValue(), name);
    } else if (name == "modes") {
      once();
      const std::string v = takeValue();
      if (v == "auto")
        a.modes = ModesKind::Auto;
      else if (v == "fit")
        a.modes = ModesKind::Fit;
      else if (v == "stat")
        a.modes = ModesKind::Stat;
      else
        bad("опция --modes должна быть auto, fit или stat");
    } else if (name == "absolute") {
      once();
      a.absolute = takeBool();
    } else if (name == "dx-max") {
      once();
      a.dxMax = parseDoubleFlag(takeValue(), name);
    } else if (name == "nr-out") {
      once();
      a.nrOut = parseInt(takeValue(), name);
    } else if (name == "quad-order") {
      once();
      a.quadOrder = parseInt(takeValue(), name);
    } else if (name == "log-span") {
      once();
      a.logSpan = parseDoubleFlag(takeValue(), name);
    } else if (name == "jobs" || name == "j") {
      onceSingle();
      a.jobs = parseInt(takeValue(), name);
    } else if (name == "m-real") {
      once();
      a.hasMReal = true;
      a.mReal = parseDoubleFlag(takeValue(), name);
    } else if (name == "m-imag") {
      once();
      a.hasMImag = true;
      a.mImag = parseDoubleFlag(takeValue(), name);
    } else if (name == "nmim") {
      once();
      a.nMIm = parseInt(takeValue(), name);
    } else if (name == "mim-step") {
      once();
      a.mImStep = parseDoubleFlag(takeValue(), name);
    } else if (name == "noise") {
      once();
      a.noise = parseDoubleFlag(takeValue(), name);
    } else if (name == "seed") {
      once();
      a.seed = parseInt(takeValue(), name);
    } else if (name == "out-dir") {
      once();
      a.outDir = takeValue();
    } else if (name == "out") {
      once();
      a.out = takeValue();
    } else if (name == "json") {
      once();
      a.json = takeValue();
    } else if (name == "report") {
      once();
      a.report = takeValue();
    } else if (name == "no-plot") {
      once();
      a.noPlot = takeBool();
    } else if (name == "keep-plot-tmp") {
      once();
      (void)takeBool();
      retired.emplace_back(
          "[warning] --keep-plot-tmp is retired; plots are written in one step "
          "without temporary files (ignored)\n");
    } else if (name == "plot-format") {
      once();
      const std::string v = takeValue();
      if (v != "pdf" && v != "png" && v != "svg")
        bad("опция --plot-format должна быть pdf, png или svg");
      a.plotFormat = v;
    } else if (name == "plotting") {
      once();
      (void)takeValue();
      retired.emplace_back(
          "[warning] --plotting is retired; only the native SVG backend is "
          "available (ignored)\n");
    } else if (name == "plot-dpi") {
      once();
      (void)parseDoubleFlag(takeValue(), name);
      retired.emplace_back(
          "[warning] --plot-dpi is retired; the native SVG backend renders "
          "without DPI settings (ignored)\n");
    } else if (name == "plot-font-size") {
      once();
      a.plotFontSize = parseDoubleFlag(takeValue(), name);
    } else if (name == "plot-best-limit") {
      once();
      a.plotBestLimit = parseInt(takeValue(), name);
    } else if (name == "spectra") {
      once();
      a.spectra = takeBool();
    } else if (name == "no-spectra") {
      once();
      a.spectra = false;
    } else if (name == "spectrum-points") {
      onceSingle();
      a.spectrumPoints = parseInt(takeValue(), name);
      if (a.spectrumPoints < 2 || a.spectrumPoints > 512)
        bad("опция --spectrum-points должна быть от 2 до 512");
    } else if (name == "spectrum-wl-min") {
      once();
      a.spectrumWlMin = parseDoubleFlag(takeValue(), name);
    } else if (name == "spectrum-wl-max") {
      once();
      a.spectrumWlMax = parseDoubleFlag(takeValue(), name);
    } else if (name == "depol-ratio-cons") {
      once();
      a.depolRatioCons = takeBool();
      a.depolRatioExplicit = true;
    } else if (name == "no-depol-ratio-cons") {
      once();
      a.depolRatioCons = false;
    } else if (name == "depol-ratio-w") {
      once();
      a.depolRatioW = parseDoubleFlag(takeValue(), name);
    } else if (name == "depol-ratio-mode") {
      once();
      const std::string v = takeValue();
      if (v == "func")
        a.depolRatioMode = DepolMode::Func;
      else if (v == "rank")
        a.depolRatioMode = DepolMode::Rank;
      else
        bad("опция --depol-ratio-mode должна быть func или rank");
    } else if (name == "batch") {
      once();
      a.batch = takeValue();
    } else if (name == "batch-out-dir") {
      once();
      a.batchOutDir = takeValue();
    } else if (name == "batch-thin") {
      once();
      a.batchThin = parseDoubleFlag(takeValue(), name);
    } else if (name == "lidar-ratio-cons") {
      once();
      a.lidarRatioCons = takeBool();
    } else if (name == "lidar-ratio-w") {
      once();
      a.lidarRatioW = parseDoubleFlag(takeValue(), name);
    } else if (name == "lidar-ratio-iter") {
      once();
      a.lidarRatioIter = parseInt(takeValue(), name);
    } else if (name == "sphere-frac") {
      once();
      a.sphereFrac = parseDoubleFlag(takeValue(), name);
      a.sphereFracSet = true;
    } else if (name == "sfrac-min") {
      once();
      a.sfracMin = parseDoubleFlag(takeValue(), name);
    } else if (name == "sfrac-max") {
      once();
      a.sfracMax = parseDoubleFlag(takeValue(), name);
    } else if (name == "n-sfrac") {
      onceSingle();
      a.nSfrac = parseInt(takeValue(), name);
      if (a.nSfrac < 1 || a.nSfrac > 1001)
        bad("опция --n-sfrac должна быть от 1 до 1001");
    } else {
      bad("неизвестная опция --" + name);
    }
  }

  if (a.help || a.version) return a;

  if (seen.count("tables") && seen.count("type"))
    bad("опции --tables и --type взаимоисключающие");
  const bool mixtureOpts = a.sphereFracSet || seen.count("sfrac-min") ||
                          seen.count("sfrac-max") || seen.count("n-sfrac");
  for (const std::string& warning : retired)
    std::fputs(warning.c_str(), stderr);
  for (const std::string& warning :
       validateArgs(a, seen.count("tables") > 0, mixtureOpts))
    std::fputs(warning.c_str(), stderr);
  return a;
}

}  // namespace csolve
