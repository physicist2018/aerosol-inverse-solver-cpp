// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "csolve/core/args.hpp"
#include "csolve/render/report_doc.hpp"
#include "test_util.hpp"

using namespace csolve;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir() {
  static int counter = 0;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path p = fs::temp_directory_path() /
                     ("csolve_report_test_" + std::to_string(stamp) + "_" +
                      std::to_string(counter++));
  fs::create_directories(p);
  return p;
}

std::string readAll(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void writeTextFile(const fs::path& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary);
  out << text;
}

const char* kTestSvg =
    R"(<?xml version="1.0" encoding="utf-8"?><svg xmlns="http://www.w3.org/2000/svg" width="200" height="100"><rect width="200" height="100" fill="#ffffff"/></svg>)";

std::uint16_t le16(const std::string& d, std::size_t off) {
  if (off + 2 > d.size()) return 0;
  return static_cast<std::uint16_t>(
      static_cast<unsigned char>(d[off]) |
      (static_cast<std::uint16_t>(static_cast<unsigned char>(d[off + 1])) << 8));
}

}  // namespace

TEST(ReportNumFormat) {
  CHECK(reportNum(1.23456) == "1.235");
  CHECK(reportNum(0.0) == "0");
  CHECK(reportNum(-12.5) == "-12.5");
  CHECK(reportNum(std::numeric_limits<double>::quiet_NaN()) == "—");
  CHECK(reportNum(std::numeric_limits<double>::infinity()) == "—");
}

TEST(ReportAppliedOptions) {
  Args a;
  a.argv = {"--data", "x y.json", "--r0-min", "-1", "-h"};
  const std::vector<std::string> lines = appliedOptionLines(a);
  CHECK(lines.size() == 5);
  CHECK(lines[0] == "Повторить: aerosol-inverse-solver-cpp --data 'x y.json' --r0-min -1 -h");
  CHECK(lines[1].empty());
  CHECK(lines[2] == "--data 'x y.json'");
  CHECK(lines[3] == "--r0-min -1");
  CHECK(lines[4] == "-h");

  Args empty;
  CHECK(appliedOptionLines(empty).empty());
}

TEST(WriteDocxStored) {
  const fs::path dir = makeTempDir();
  const fs::path svg = dir / "figure.svg";
  writeTextFile(svg, kTestSvg);

  std::ostringstream so, se;
  Console con(so, se, false);

  ReportDoc doc;
  doc.title = "Title";
  doc.meta = "meta";
  doc.options = {"Повторить: aerosol-inverse-solver-cpp --data x.json", "", "--data x.json"};
  doc.text = "=== Channel agreement ===\ng = 1 < 2 & 3\n";
  doc.warnings = "[warning] something happened";

  ReportTable t;
  t.title = "Microphysics";
  t.headers = {"H, m", "V", "N & reff"};
  t.rows = {{"100", "1.5", "nan"}, {"200", "2.5", "3"}};
  doc.tables.push_back(t);

  doc.sections.push_back(
      {"Plots", {{svg.string(), "caption"}, {"/nonexistent.svg", "lost"}}});

  const fs::path path = dir / "report.docx";
  writeReportDoc(dir.string(), "report.docx", doc, con);

  const std::string data = readAll(path);
  CHECK(data.size() > 4);
  CHECK(data.compare(0, 4, "PK\x03\x04") == 0);
  CHECK(data.find("[Content_Types].xml") != std::string::npos);
  CHECK(data.find("word/document.xml") != std::string::npos);
  CHECK(data.find("word/_rels/document.xml.rels") != std::string::npos);
  CHECK(data.find("word/media/image1.svg") != std::string::npos);
  CHECK(data.find("image/svg+xml") != std::string::npos);
  CHECK(data.find("asvg:svgBlip") != std::string::npos);
  CHECK(data.find("r:embed=\"rId1\"") != std::string::npos);
  CHECK(data.find("g = 1 &lt; 2 &amp; 3") != std::string::npos);
  CHECK(data.find("Применённые опции") != std::string::npos);
  CHECK(data.find("Предупреждения") != std::string::npos);
  CHECK(data.find("Microphysics") != std::string::npos);
  CHECK(data.find("caption") != std::string::npos);
  CHECK(data.find("cx=\"6120000\" cy=\"3060000\"") != std::string::npos);
  CHECK(data.find("image1.png") == std::string::npos);
  CHECK(se.str().find("figure not found") != std::string::npos);
}

TEST(WriteOdtStored) {
  const fs::path dir = makeTempDir();
  const fs::path svg = dir / "figure.svg";
  writeTextFile(svg, kTestSvg);

  std::ostringstream so, se;
  Console con(so, se, false);

  ReportDoc doc;
  doc.title = "Title";
  doc.meta = "meta";
  doc.text = "line  one\n";
  doc.sections.push_back({"", {{svg.string(), "cap"}}});

  writeReportDoc(dir.string(), "report.odt", doc, con);
  const std::string data = readAll(dir / "report.odt");

  CHECK(data.size() > 4);
  CHECK(data.compare(0, 4, "PK\x03\x04") == 0);
  CHECK(le16(data, 8) == 0);  // mimetype is stored
  const std::size_t nameLen = le16(data, 26);
  const std::size_t extra = le16(data, 28);
  CHECK(data.substr(30, nameLen) == "mimetype");
  const std::string mime = "application/vnd.oasis.opendocument.text";
  CHECK(data.compare(30 + nameLen + extra, mime.size(), mime) == 0);

  CHECK(data.find("content.xml") != std::string::npos);
  CHECK(data.find("Pictures/image1.svg") != std::string::npos);
  CHECK(data.find("xlink:href=\"Pictures/image1.svg\"") !=
        std::string::npos);
  CHECK(data.find("xlink:actuate=\"onLoad\"/></draw:frame>") !=
        std::string::npos);
  CHECK(data.find("line<text:s/><text:s/>one") != std::string::npos);
  CHECK(data.find("image/svg+xml") != std::string::npos);
  CHECK(data.find("draw:image") != std::string::npos);
}

TEST(ReportUnknownExtensionIsDocx) {
  const fs::path dir = makeTempDir();
  std::ostringstream so, se;
  Console con(so, se, false);
  ReportDoc doc;
  doc.title = "Title";
  doc.meta = "meta";
  doc.text = "log\n";
  writeReportDoc(dir.string(), "report.txt", doc, con);
  const std::string data = readAll(dir / "report.txt");
  CHECK(data.compare(0, 4, "PK\x03\x04") == 0);
  CHECK(data.find("word/document.xml") != std::string::npos);
  CHECK(data.find("content.xml") == std::string::npos);
}
