// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

#include <string>
#include <vector>

#include "args.hpp"
#include "console.hpp"

namespace csolve {

// Table of the report document: title, header row and body rows.
struct ReportTable {
  std::string title;
  std::vector<std::string> headers;
  std::vector<std::vector<std::string>> rows;
};

// Figure of the report document. The image file is produced by the regular
// plotting backend (always SVG when --report is requested).
struct ReportFigure {
  std::string path;
  std::string caption;
};

// Figures sharing a common heading.
struct ReportSection {
  std::string title;
  std::vector<ReportFigure> figures;
};

// Everything that goes into a .docx/.odt report.
struct ReportDoc {
  std::string title;
  std::string meta;
  std::vector<std::string> options;
  std::string text;
  std::string warnings;
  std::vector<ReportTable> tables;
  std::vector<ReportSection> sections;
};

// Current local time as "YYYY-MM-DD HH:MM:SS".
std::string reportTimestamp();

// Compact number for report tables (%.4g); non-finite values become an em
// dash, matching the Go implementation.
std::string reportNum(double v);

// Options applied in the current run: a repeat command and one option per
// line. Empty when the original argv is unknown.
std::vector<std::string> appliedOptionLines(const Args& a);

// Writes a .odt when file ends with .odt, otherwise a .docx. dir is the base
// directory for relative paths (out dir / batch out dir). Missing figures are
// reported as warnings and skipped.
void writeReportDoc(const std::string& dir, const std::string& file,
                    const ReportDoc& doc, const Console& c);

}  // namespace csolve
