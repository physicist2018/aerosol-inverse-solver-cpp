// SPDX-License-Identifier: GPL-3.0-or-later
// Shim re-export. New code should spell `#include "csolve/app/export_service.hpp"`;
// old `#include "export_service.hpp"` keeps working through the src/ and app/ include
// directories. The real header is the single source of truth.
#pragma once
#include "../../../app/export_service.hpp"
