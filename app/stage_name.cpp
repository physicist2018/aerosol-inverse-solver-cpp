// SPDX-License-Identifier: GPL-3.0-or-later
#include "csolve/app/stage_name.hpp"

namespace csolve::app {

const char* stageName(csolve::Stage s, StageNameStyle style) {
  if (style == StageNameStyle::Web) {
    switch (s) {
      case csolve::Stage::Prepare:
        return "Подготовка";
      case csolve::Stage::Design:
        return "Построение матриц";
      case csolve::Stage::Scan:
        return "Перебор решений";
      case csolve::Stage::Output:
        return "Профиль";
      case csolve::Stage::Spectra:
        return "Спектры";
      default:
        return "Готово";
    }
  }
  switch (s) {
    case csolve::Stage::Prepare:
      return "Подготовка таблиц";
    case csolve::Stage::Design:
      return "Построение матриц";
    case csolve::Stage::Scan:
      return "Сканирование решений";
    case csolve::Stage::Output:
      return "Расчёт результатов";
    case csolve::Stage::Spectra:
      return "Спектры";
    case csolve::Stage::Done:
      return "Готово";
  }
  return "";
}

}  // namespace csolve::app