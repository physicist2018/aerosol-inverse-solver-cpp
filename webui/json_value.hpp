// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Thin shim: the shared JSON value lives in the data layer
// (include/csolve/data/json_value.hpp) so the measurement/result I/O and the
// web API use one type. Kept under the webui/ name so existing includes keep
// working, and so code inside `namespace webui` can refer to `Json` without
// spelling `csolve::` everywhere.

#pragma once

#include "csolve/data/json_value.hpp"

namespace webui {

using Json = csolve::Json;

inline Json numberArray(const std::vector<double>& v) {
  return csolve::numberArray(v);
}

}  // namespace webui
