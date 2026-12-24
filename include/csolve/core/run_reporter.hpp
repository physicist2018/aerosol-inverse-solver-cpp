// SPDX-License-Identifier: GPL-3.0-or-later
// Shim re-export. New code should spell `#include "csolve/core/run_reporter.hpp"`;
// old `#include "run_reporter.hpp"` keeps working through the src/ and app/ include
// directories. The real header is the single source of truth.
#pragma once
#include "../../../src/run_reporter.hpp"
