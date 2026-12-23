// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Conversions between csolve model types and the JSON used by the web API.

#include "args.hpp"
#include "batch.hpp"
#include "json_value.hpp"
#include "measurement.hpp"

namespace webui {

Json argsToJson(const csolve::Args& a);
void applyArgs(const Json& patch, csolve::Args& a);

Json measurementToJson(const csolve::MeasurementInput& in);
csolve::MeasurementInput measurementFromJson(const Json& j);

Json batchToJson(const csolve::BatchInput& b);
csolve::BatchInput batchFromJson(const Json& j);

}  // namespace webui
