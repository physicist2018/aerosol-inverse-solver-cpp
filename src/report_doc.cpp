// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#include "report_doc.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace csolve {

namespace {

namespace fs = std::filesystem;

// ---------------------------------------------------------------- ZIP ------

void put16(std::string& out, std::uint16_t v) {
  out.push_back(static_cast<char>(v & 0xFFu));
  out.push_back(static_cast<char>((v >> 8) & 0xFFu));
}

void put32(std::string& out, std::uint32_t v) {
  out.push_back(static_cast<char>(v & 0xFFu));
  out.push_back(static_cast<char>((v >> 8) & 0xFFu));
  out.push_back(static_cast<char>((v >> 16) & 0xFFu));
  out.push_back(static_cast<char>((v >> 24) & 0xFFu));
}

std::uint32_t crc32(const std::string& data) {
  static const std::array<std::uint32_t, 256> table = [] {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t c = i;
      for (int k = 0; k < 8; ++k)
        c = (c & 1u) != 0u ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  std::uint32_t c = 0xFFFFFFFFu;
  for (unsigned char b : data)
    c = table[(c ^ b) & 0xFFu] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

std::tm localTime() {
  const std::time_t t = std::time(nullptr);
  std::tm lt{};
#ifdef _WIN32
  localtime_s(&lt, &t);
#else
  localtime_r(&t, &lt);
#endif
  return lt;
}

void dosDateTime(std::uint16_t& time, std::uint16_t& date) {
  const std::tm lt = localTime();
  time = static_cast<std::uint16_t>((lt.tm_hour << 11) | (lt.tm_min << 5) |
                                    (lt.tm_sec / 2));
  const int year = lt.tm_year + 1900;
  const int y = year < 1980 ? 0 : year - 1980;
  date = static_cast<std::uint16_t>((y << 9) | ((lt.tm_mon + 1) << 5) |
                                    lt.tm_mday);
}

struct ZipEntry {
  std::string name;
  std::string data;
};

// Stored (uncompressed) ZIP archive. This keeps the report writer free of an
// external compression dependency; Word/LibreOffice accept stored entries.
void writeStoredZip(const std::string& path,
                    const std::vector<ZipEntry>& entries) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) throw std::runtime_error("failed to create report: " + path);

  std::uint16_t dtime = 0;
  std::uint16_t ddate = 0;
  dosDateTime(dtime, ddate);

  struct Central {
    std::string name;
    std::uint32_t crc = 0;
    std::uint32_t size = 0;
    std::uint32_t offset = 0;
  };
  std::vector<Central> central;
  central.reserve(entries.size());
  std::uint32_t offset = 0;

  for (const ZipEntry& e : entries) {
    const std::uint32_t crc = crc32(e.data);
    const std::uint32_t size = static_cast<std::uint32_t>(e.data.size());
    const std::uint16_t nameLen = static_cast<std::uint16_t>(e.name.size());

    std::string hdr;
    hdr.reserve(30 + e.name.size());
    put32(hdr, 0x04034b50u);
    put16(hdr, 20);  // version needed
    put16(hdr, 0);   // flags
    put16(hdr, 0);   // method: stored
    put16(hdr, dtime);
    put16(hdr, ddate);
    put32(hdr, crc);
    put32(hdr, size);
    put32(hdr, size);
    put16(hdr, nameLen);
    put16(hdr, 0);  // extra length
    hdr += e.name;

    out.write(hdr.data(), static_cast<std::streamsize>(hdr.size()));
    out.write(e.data.data(), static_cast<std::streamsize>(e.data.size()));
    if (!out) throw std::runtime_error("failed to write report: " + path);

    central.push_back({e.name, crc, size, offset});
    offset += static_cast<std::uint32_t>(hdr.size() + e.data.size());
  }

  const std::uint32_t centralOffset = offset;
  std::string dir;
  for (const Central& c : central) {
    const std::uint16_t nameLen = static_cast<std::uint16_t>(c.name.size());
    put32(dir, 0x02014b50u);
    put16(dir, 20);  // version made by
    put16(dir, 20);  // version needed
    put16(dir, 0);   // flags
    put16(dir, 0);   // method
    put16(dir, dtime);
    put16(dir, ddate);
    put32(dir, c.crc);
    put32(dir, c.size);
    put32(dir, c.size);
    put16(dir, nameLen);
    put16(dir, 0);  // extra
    put16(dir, 0);  // comment
    put16(dir, 0);  // disk start
    put16(dir, 0);  // internal attrs
    put32(dir, 0);  // external attrs
    put32(dir, c.offset);
    dir += c.name;
  }

  std::string eocd;
  put32(eocd, 0x06054b50u);
  put16(eocd, 0);  // disk
  put16(eocd, 0);  // central disk
  put16(eocd, static_cast<std::uint16_t>(central.size()));
  put16(eocd, static_cast<std::uint16_t>(central.size()));
  put32(eocd, static_cast<std::uint32_t>(dir.size()));
  put32(eocd, centralOffset);
  put16(eocd, 0);  // comment length

  out.write(dir.data(), static_cast<std::streamsize>(dir.size()));
  out.write(eocd.data(), static_cast<std::streamsize>(eocd.size()));
  if (!out) throw std::runtime_error("failed to write report: " + path);
}

// ------------------------------------------------------------ helpers ------

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::vector<std::string> splitLines(const std::string& s) {
  std::string t = s;
  while (!t.empty() && t.back() == '\n') t.pop_back();
  std::vector<std::string> out;
  std::size_t start = 0;
  for (;;) {
    const std::size_t pos = t.find('\n', start);
    if (pos == std::string::npos) {
      out.push_back(t.substr(start));
      break;
    }
    out.push_back(t.substr(start, pos - start));
    start = pos + 1;
  }
  return out;
}

std::string xmlEscape(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (char ch : s) {
    switch (ch) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      case '\'':
        out += "&apos;";
        break;
      default:
        out += ch;
        break;
    }
  }
  return out;
}

std::string odtText(const std::string& s) {
  const std::string esc = xmlEscape(s);
  std::string out;
  out.reserve(esc.size() + 16);
  for (char ch : esc) {
    if (ch == '\t')
      out += "<text:tab/>";
    else if (ch == ' ')
      out += "<text:s/>";
    else
      out += ch;
  }
  return out;
}

std::string quoteArg(const std::string& s) {
  static const char* kSpecial = " \t\n\"'\\$`";
  if (s.empty() || s.find_first_of(kSpecial) != std::string::npos) {
    std::string out = "'";
    for (char ch : s) {
      if (ch == '\'')
        out += "'\\''";
      else
        out += ch;
    }
    out += "'";
    return out;
  }
  return s;
}

std::string joinArgs(const std::vector<std::string>& args) {
  std::string out;
  for (std::size_t i = 0; i < args.size(); ++i) {
    if (i != 0) out += ' ';
    out += quoteArg(args[i]);
  }
  return out;
}

bool readFileBytes(const std::string& path, std::string& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  out = ss.str();
  return true;
}

// Parses width/height from the <svg> root attributes. Only the first part of
// the document is scanned so that style properties cannot interfere.
bool svgSize(const std::string& svg, double& w, double& h) {
  const std::string head = svg.substr(0, std::min<std::size_t>(svg.size(), 4096));
  auto attr = [&head](const std::string& name, double& value) -> bool {
    const std::string key = name + "=\"";
    std::size_t pos = 0;
    while ((pos = head.find(key, pos)) != std::string::npos) {
      const bool boundary =
          pos == 0 ||
          std::isspace(static_cast<unsigned char>(head[pos - 1])) != 0 ||
          head[pos - 1] == '<';
      if (!boundary) {
        pos += key.size();
        continue;
      }
      const std::size_t begin = pos + key.size();
      const std::size_t end = head.find('"', begin);
      if (end == std::string::npos) return false;
      const std::string num = head.substr(begin, end - begin);
      char* tail = nullptr;
      const double d = std::strtod(num.c_str(), &tail);
      if (tail == num.c_str() || !(d > 0.0)) return false;
      value = d;
      return true;
    }
    return false;
  };
  return attr("width", w) && attr("height", h);
}

// Report figures are scaled to 17 cm width; the height follows the SVG ratio.
void imageSizeCm(const std::string& svg, double& wcm, double& hcm) {
  double w = 1100.0;
  double h = 800.0;
  if (!svgSize(svg, w, h)) {
    w = 1100.0;
    h = 800.0;
  }
  wcm = 17.0;
  hcm = 17.0 * h / w;
}

// ------------------------------------------------------ loaded document ----

struct LoadedFigure {
  std::string caption;
  std::string svg;
  double wcm = 0.0;
  double hcm = 0.0;
};

struct LoadedSection {
  std::string title;
  std::vector<LoadedFigure> figures;
};

std::vector<LoadedSection> loadSections(const std::vector<ReportSection>& in,
                                        const Console& c) {
  std::vector<LoadedSection> out;
  for (const ReportSection& s : in) {
    LoadedSection ls;
    ls.title = s.title;
    for (const ReportFigure& f : s.figures) {
      std::string svg;
      if (!readFileBytes(f.path, svg) || svg.empty()) {
        c.warnf("[warning] report: figure not found: %s\n", f.path.c_str());
        continue;
      }
      LoadedFigure lf;
      lf.caption = f.caption;
      lf.svg = std::move(svg);
      imageSizeCm(lf.svg, lf.wcm, lf.hcm);
      ls.figures.push_back(std::move(lf));
    }
    if (!ls.title.empty() || !ls.figures.empty()) out.push_back(std::move(ls));
  }
  return out;
}

// ---------------------------------------------------------------- DOCX -----

std::string docxPageBreak() {
  return R"(<w:p><w:r><w:br w:type="page"/></w:r></w:p>)";
}

std::string docxPara(const std::string& text, bool bold, bool mono,
                     int sizeHalf) {
  std::string rpr = "<w:rPr>";
  if (mono)
    rpr += R"(<w:rFonts w:ascii="Courier New" w:hAnsi="Courier New" w:cs="Courier New"/>)";
  if (bold) rpr += "<w:b/>";
  rpr += "<w:sz w:val=\"" + std::to_string(sizeHalf) +
         "\"/><w:szCs w:val=\"" + std::to_string(sizeHalf) + "\"/></w:rPr>";
  return R"(<w:p><w:pPr><w:spacing w:after="0" w:line="240" w:lineRule="auto"/></w:pPr><w:r>)" +
         rpr + R"(<w:t xml:space="preserve">)" + xmlEscape(text) +
         R"(</w:t></w:r></w:p>)";
}

std::string docxCaption(const std::string& text) {
  return R"(<w:p><w:pPr><w:spacing w:before="0" w:after="0" w:line="240" w:lineRule="auto"/></w:pPr><w:r><w:rPr><w:i/><w:sz w:val="16"/><w:szCs w:val="16"/></w:rPr><w:t xml:space="preserve">)" +
         xmlEscape(text) + R"(</w:t></w:r></w:p>)";
}

std::string docxImage(long long cx, long long cy, int idx,
                      const std::string& name) {
  const std::string id = std::to_string(idx);
  const std::string rid = "rId" + id;
  const std::string w = std::to_string(cx);
  const std::string h = std::to_string(cy);
  return R"(<w:p><w:pPr><w:jc w:val="center"/></w:pPr><w:r><w:drawing><wp:inline distT="0" distB="0" distL="0" distR="0"><wp:extent cx=")" +
         w + R"(" cy=")" + h + R"("/><wp:docPr id=")" + id +
         R"(" name="Picture )" + id +
         R"("/><a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic><pic:nvPicPr><pic:cNvPr id=")" +
         id + R"(" name=")" + name +
         R"("/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed=")" +
         rid +
         R"("><a:extLst><a:ext uri="{96DAC541-7B7A-43D3-8B79-37D633B846F1}"><asvg:svgBlip xmlns:asvg="http://schemas.microsoft.com/office/drawing/2016/SVG/main" r:embed=")" +
         rid +
         R"("/></a:ext></a:extLst></a:blip><a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx=")" +
         w + R"(" cy=")" + h +
         R"("/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p>)";
}

std::string docxFigure(const LoadedFigure& fig, int idx) {
  const long long cx =
      static_cast<long long>(std::llround(fig.wcm / 2.54 * 914400.0));
  const long long cy =
      static_cast<long long>(std::llround(fig.hcm / 2.54 * 914400.0));
  std::string out =
      docxImage(cx, cy, idx, "image" + std::to_string(idx) + ".svg");
  if (!fig.caption.empty()) out += docxCaption(fig.caption);
  out += docxPageBreak();
  return out;
}

std::string docxCell(const std::string& text, bool bold, int width) {
  std::string rpr = R"(<w:rPr><w:rFonts w:ascii="Courier New" w:hAnsi="Courier New" w:cs="Courier New"/>)";
  if (bold) rpr += "<w:b/>";
  rpr += R"(<w:sz w:val="14"/><w:szCs w:val="14"/></w:rPr>)";
  return R"(<w:tc><w:tcPr><w:tcW w:w=")" + std::to_string(width) +
         R"(" w:type="dxa"/></w:tcPr><w:p><w:pPr><w:spacing w:before="0" w:after="0" w:line="200" w:lineRule="auto"/></w:pPr><w:r>)" +
         rpr + R"(<w:t xml:space="preserve">)" + xmlEscape(text) +
         R"(</w:t></w:r></w:p></w:tc>)";
}

std::string docxTable(const ReportTable& t) {
  if (t.headers.empty()) return {};
  const int totalW = 9638;  // A4 text width in twips at 2 cm margins
  const int colW = totalW / static_cast<int>(t.headers.size());
  std::string b;
  b += R"(<w:tbl><w:tblPr><w:tblW w:w=")" + std::to_string(totalW) +
       R"(" w:type="dxa"/><w:tblBorders>)";
  for (const char* side : {"top", "left", "bottom", "right", "insideH",
                           "insideV"}) {
    b += "<w:" + std::string(side) +
         R"( w:val="single" w:sz="4" w:space="0" w:color="000000"/>)";
  }
  b += R"(</w:tblBorders><w:tblLayout w:type="fixed"/></w:tblPr><w:tblGrid>)";
  for (std::size_t i = 0; i < t.headers.size(); ++i)
    b += "<w:gridCol w:w=\"" + std::to_string(colW) + "\"/>";
  b += R"(</w:tblGrid><w:tr><w:trPr><w:tblHeader/></w:trPr>)";
  for (const std::string& h : t.headers) b += docxCell(h, true, colW);
  b += "</w:tr>";
  for (const auto& row : t.rows) {
    b += "<w:tr>";
    for (std::size_t i = 0; i < t.headers.size(); ++i) {
      const std::string v = i < row.size() ? row[i] : std::string();
      b += docxCell(v, false, colW);
    }
    b += "</w:tr>";
  }
  b += "</w:tbl>";
  if (!t.title.empty()) b += docxCaption(t.title);
  b += docxPageBreak();
  return b;
}

void writeDocx(const std::string& path, const ReportDoc& doc,
               const std::vector<LoadedSection>& sections) {
  std::vector<const LoadedFigure*> flat;
  for (const LoadedSection& s : sections)
    for (const LoadedFigure& f : s.figures) flat.push_back(&f);

  std::string body;
  body += docxPara(doc.title, true, false, 28);
  body += docxPara(doc.meta, false, false, 18);
  if (!doc.options.empty()) {
    body += docxPara("Применённые опции", true, false, 22);
    for (const std::string& ln : doc.options)
      body += docxPara(ln, false, true, 16);
  }
  for (const std::string& ln : splitLines(doc.text))
    body += docxPara(ln, false, true, 16);
  for (const ReportTable& t : doc.tables) body += docxTable(t);

  int imgIdx = 0;
  for (const LoadedSection& s : sections) {
    if (!s.title.empty()) body += docxPara(s.title, true, false, 22);
    for (const LoadedFigure& f : s.figures) {
      ++imgIdx;
      body += docxFigure(f, imgIdx);
    }
  }
  if (!doc.warnings.empty()) {
    body += docxPara("Предупреждения", true, false, 22);
    for (const std::string& ln : splitLines(doc.warnings))
      body += docxPara(ln, false, true, 16);
  } else {
    const std::string pb = docxPageBreak();
    if (body.size() >= pb.size() &&
        body.compare(body.size() - pb.size(), pb.size(), pb) == 0)
      body.resize(body.size() - pb.size());
  }

  const std::string document =
      R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing" xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture"><w:body>)" +
      body +
      R"(<w:sectPr><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1134" w:right="1134" w:bottom="1134" w:left="1134" w:header="708" w:footer="708" w:gutter="0"/></w:sectPr></w:body></w:document>)";

  const std::string contentTypes =
      R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Default Extension="svg" ContentType="image/svg+xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>)";

  const std::string rootRels =
      R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>)";

  std::vector<ZipEntry> entries;
  entries.push_back({"[Content_Types].xml", contentTypes});
  entries.push_back({"_rels/.rels", rootRels});
  if (!flat.empty()) {
    std::string rels =
        R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)";
    for (std::size_t i = 0; i < flat.size(); ++i) {
      const std::string n = std::to_string(i + 1);
      rels += R"(<Relationship Id="rId)" + n +
              R"(" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="media/image)" +
              n + R"(.svg"/>)";
    }
    rels += "</Relationships>";
    entries.push_back({"word/_rels/document.xml.rels", rels});
  }
  entries.push_back({"word/document.xml", document});
  for (std::size_t i = 0; i < flat.size(); ++i) {
    entries.push_back(
        {"word/media/image" + std::to_string(i + 1) + ".svg", flat[i]->svg});
  }
  writeStoredZip(path, entries);
}

// ----------------------------------------------------------------- ODT -----

constexpr const char* kOdtMime = "application/vnd.oasis.opendocument.text";

std::string odtPara(const std::string& text, const std::string& style) {
  return "<text:p text:style-name=\"" + style + "\">" + odtText(text) +
         "</text:p>";
}

std::string odtPageBreak() { return odtPara("", "PageBreak"); }

std::string odtImage(double wcm, double hcm, int idx) {
  char wb[32];
  char hb[32];
  std::snprintf(wb, sizeof(wb), "%.2fcm", wcm);
  std::snprintf(hb, sizeof(hb), "%.2fcm", hcm);
  const std::string n = std::to_string(idx);
  return "<text:p><draw:frame draw:name=\"image" + n +
         "\" text:anchor-type=\"as-char\" svg:width=\"" + wb +
         "\" svg:height=\"" + hb +
         "\"><draw:image xlink:href=\"Pictures/image" + n +
         ".svg\" xlink:type=\"simple\" xlink:show=\"embed\" "
         "xlink:actuate=\"onLoad\"/></draw:frame></text:p>";
}

std::string odtCell(const std::string& text, const std::string& style) {
  return R"(<table:table-cell table:style-name="TableCells" office:value-type="string"><text:p text:style-name=")" +
         style + "\">" + odtText(text) + "</text:p></table:table-cell>";
}

std::string odtTable(const ReportTable& t) {
  if (t.headers.empty()) return {};
  std::string b;
  b += R"(<table:table table:name="ReportTable" table:style-name="ReportTable"><table:table-column table:number-columns-repeated=")" +
       std::to_string(t.headers.size()) + R"("/><table:table-header-rows><table:table-row>)";
  for (const std::string& h : t.headers) b += odtCell(h, "TableHeader");
  b += "</table:table-row></table:table-header-rows>";
  for (const auto& row : t.rows) {
    b += "<table:table-row>";
    for (std::size_t i = 0; i < t.headers.size(); ++i) {
      const std::string v = i < row.size() ? row[i] : std::string();
      b += odtCell(v, "TableText");
    }
    b += "</table:table-row>";
  }
  b += "</table:table>";
  if (!t.title.empty()) b += odtPara(t.title, "ReportCaption");
  b += odtPageBreak();
  return b;
}

void writeOdt(const std::string& path, const ReportDoc& doc,
              const std::vector<LoadedSection>& sections) {
  std::string body;
  body += odtPara(doc.title, "ReportTitle");
  body += odtPara(doc.meta, "ReportMeta");
  if (!doc.options.empty()) {
    body += odtPara("Применённые опции", "ReportHeading");
    for (const std::string& ln : doc.options)
      body += odtPara(ln, "Preformatted_20_Text");
  }
  for (const std::string& ln : splitLines(doc.text))
    body += odtPara(ln, "Preformatted_20_Text");
  for (const ReportTable& t : doc.tables) body += odtTable(t);

  int imgIdx = 0;
  for (const LoadedSection& s : sections) {
    if (!s.title.empty()) body += odtPara(s.title, "ReportHeading");
    for (const LoadedFigure& f : s.figures) {
      ++imgIdx;
      body += odtImage(f.wcm, f.hcm, imgIdx);
      if (!f.caption.empty()) body += odtPara(f.caption, "ReportCaption");
      body += odtPageBreak();
    }
  }
  if (!doc.warnings.empty()) {
    body += odtPara("Предупреждения", "ReportHeading");
    for (const std::string& ln : splitLines(doc.warnings))
      body += odtPara(ln, "Preformatted_20_Text");
  } else {
    const std::string pb = odtPageBreak();
    if (body.size() >= pb.size() &&
        body.compare(body.size() - pb.size(), pb.size(), pb) == 0)
      body.resize(body.size() - pb.size());
  }

  const std::string content =
      R"(<?xml version="1.0" encoding="UTF-8"?><office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" xmlns:xlink="http://www.w3.org/1999/xlink" office:version="1.2"><office:body><office:text>)" +
      body + "</office:text></office:body></office:document-content>";

  const std::string styles =
      R"(<?xml version="1.0" encoding="UTF-8"?><office:document-styles xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" office:version="1.2"><office:styles><style:style style:name="Standard" style:family="paragraph"/><style:style style:name="ReportTitle" style:family="paragraph" style:parent-style-name="Standard"><style:text-properties fo:font-size="14pt" fo:font-weight="bold"/></style:style><style:style style:name="ReportMeta" style:family="paragraph" style:parent-style-name="Standard"><style:text-properties fo:font-size="9pt"/></style:style><style:style style:name="ReportHeading" style:family="paragraph" style:parent-style-name="Standard"><style:text-properties fo:font-size="11pt" fo:font-weight="bold"/></style:style><style:style style:name="ReportCaption" style:family="paragraph" style:parent-style-name="Standard"><style:text-properties fo:font-size="8pt" fo:font-style="italic"/></style:style><style:style style:name="PageBreak" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:break-before="page"/></style:style><style:style style:name="ReportTable" style:family="table"><style:table-properties style:width="17cm"/></style:style><style:style style:name="TableCells" style:family="table-cell"><style:table-cell-properties fo:padding="0.02in" fo:border="0.5pt solid #000000"/></style:style><style:style style:name="TableHeader" style:family="paragraph" style:parent-style-name="Standard"><style:text-properties fo:font-family="monospace" fo:font-size="7pt" fo:font-weight="bold"/></style:style><style:style style:name="TableText" style:family="paragraph" style:parent-style-name="Standard"><style:text-properties fo:font-family="monospace" fo:font-size="7pt"/></style:style><style:style style:name="Preformatted_20_Text" style:family="paragraph" style:parent-style-name="Standard"><style:text-properties fo:font-family="monospace" fo:font-size="8pt"/></style:style></office:styles></office:document-styles>)";

  const std::size_t nImg = [&sections] {
    std::size_t n = 0;
    for (const LoadedSection& s : sections) n += s.figures.size();
    return n;
  }();

  std::string manifest =
      R"(<?xml version="1.0" encoding="UTF-8"?><manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2"><manifest:file-entry manifest:full-path="/" manifest:media-type=")" +
      std::string(kOdtMime) +
      R"("/><manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/><manifest:file-entry manifest:full-path="styles.xml" manifest:media-type="text/xml"/>)";
  for (std::size_t i = 0; i < nImg; ++i)
    manifest += R"(<manifest:file-entry manifest:full-path="Pictures/image)" +
                std::to_string(i + 1) +
                R"(.svg" manifest:media-type="image/svg+xml"/>)";
  manifest += "</manifest:manifest>";

  std::vector<ZipEntry> entries;
  entries.push_back({"mimetype", kOdtMime});
  entries.push_back({"content.xml", content});
  entries.push_back({"styles.xml", styles});
  entries.push_back({"META-INF/manifest.xml", manifest});
  std::size_t mediaIdx = 0;
  for (const LoadedSection& s : sections) {
    for (const LoadedFigure& f : s.figures) {
      ++mediaIdx;
      entries.push_back(
          {"Pictures/image" + std::to_string(mediaIdx) + ".svg", f.svg});
    }
  }
  writeStoredZip(path, entries);
}

}  // namespace

// ------------------------------------------------------------ public -------

std::string reportTimestamp() {
  std::tm lt = localTime();
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &lt);
  return buf;
}

std::string reportNum(double v) {
  if (!std::isfinite(v)) return "—";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.4g", v);
  return buf;
}

std::vector<std::string> appliedOptionLines(const Args& a) {
  if (a.argv.empty()) return {};
  std::vector<std::string> lines;
  lines.push_back("Повторить: csolve " + joinArgs(a.argv));
  lines.push_back("");
  std::vector<std::string> cur;
  auto flush = [&]() {
    if (cur.empty()) return;
    lines.push_back(joinArgs(cur));
    cur.clear();
  };
  for (const std::string& tok : a.argv) {
    if (!cur.empty() && (tok.rfind("--", 0) == 0 || tok == "-h")) flush();
    cur.push_back(tok);
  }
  flush();
  return lines;
}

void writeReportDoc(const std::string& dir, const std::string& file,
                    const ReportDoc& doc, const Console& c) {
  if (file.empty()) return;
  fs::path p(file);
  if (!dir.empty() && p.is_relative()) p = fs::path(dir) / p;

  const fs::path parent = p.parent_path();
  if (!parent.empty()) {
    std::error_code ec;
    fs::create_directories(parent, ec);
    if (ec)
      throw std::runtime_error("failed to create report directory: " +
                               parent.string());
  }

  const std::vector<LoadedSection> sections = loadSections(doc.sections, c);
  const std::string ext = lower(p.extension().string());
  if (ext == ".odt")
    writeOdt(p.string(), doc, sections);
  else
    writeDocx(p.string(), doc, sections);

  c.printf("report saved: %s\n", p.string().c_str());
}

}  // namespace csolve
