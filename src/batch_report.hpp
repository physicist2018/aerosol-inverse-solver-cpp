// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Batch report builders (render layer): they turn the batch data model into
// report tables and documents. Kept out of the data model so the solver core
// stays free of report formatting.

#include <vector>

#include "batch.hpp"
#include "report_doc.hpp"

namespace csolve {

// Report tables derived from an in-memory batch result (the export path).
// The in-run path builds the identical tables from the run metrics.
std::vector<ReportTable> batchReportTables(const BatchInput& b,
                                           const Metrics& met);
std::vector<ReportTable> batchReportTables(const BatchInput& b,
                                           const BatchResult& r);

// Builds the batch report document: fixed title, metadata line (date, input,
// altitudes, tables, averaging, method), applied options, captured console log
// and the given report tables. Shared by runBatch (which writes the file right
// after the run) and the export service (GUI/Web write it later).
ReportDoc batchReportDoc(const BatchInput& b, const BatchReport& rep,
                         const std::vector<ReportTable>& tables);

}  // namespace csolve
