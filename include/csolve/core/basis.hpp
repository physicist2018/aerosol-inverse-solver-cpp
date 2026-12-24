// SPDX-License-Identifier: GPL-3.0-or-later
// Shim re-export. New code should spell `#include "csolve/core/basis.hpp"`;
// old `#include "basis.hpp"` keeps working through the src/ and app/ include
// directories. The real header is the single source of truth.
#pragma once
#include "../../../src/basis.hpp"
