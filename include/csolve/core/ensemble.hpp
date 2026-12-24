// SPDX-License-Identifier: GPL-3.0-or-later
// Shim re-export. New code should spell `#include "csolve/core/ensemble.hpp"`;
// old `#include "ensemble.hpp"` keeps working through the src/ and app/ include
// directories. The real header is the single source of truth.
#pragma once
#include "../../../src/ensemble.hpp"
