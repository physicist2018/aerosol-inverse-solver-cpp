// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Minimal JSON value used by the web UI for API request/response bodies. It is
// deliberately small and self-contained (no third-party dependency); number
// formatting reuses csolve::jnum for shortest round-trip output and "null" for
// NaN/Inf, which is exactly what Plotly expects for gaps.

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "json.hpp"  // csolve::jnum

namespace webui {

class Json {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };

  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool b) : type_(Type::Bool), b_(b) {}
  Json(double d) : type_(Type::Number), n_(d) {}
  Json(const char* s) : type_(Type::String), s_(s) {}
  Json(std::string s) : type_(Type::String), s_(std::move(s)) {}
  template <class T,
            std::enable_if_t<std::is_integral_v<T> &&
                                 !std::is_same_v<std::remove_cv_t<T>, bool>,
                             int> = 0>
  Json(T v) : type_(Type::Number), n_(static_cast<double>(v)) {}

  static Json array() {
    Json j;
    j.type_ = Type::Array;
    return j;
  }
  static Json object() {
    Json j;
    j.type_ = Type::Object;
    return j;
  }

  [[nodiscard]] Type type() const { return type_; }
  [[nodiscard]] bool isNull() const { return type_ == Type::Null; }
  [[nodiscard]] bool isBool() const { return type_ == Type::Bool; }
  [[nodiscard]] bool isNumber() const { return type_ == Type::Number; }
  [[nodiscard]] bool isString() const { return type_ == Type::String; }
  [[nodiscard]] bool isArray() const { return type_ == Type::Array; }
  [[nodiscard]] bool isObject() const { return type_ == Type::Object; }

  [[nodiscard]] bool asBool(bool def = false) const {
    return type_ == Type::Bool ? b_ : def;
  }
  [[nodiscard]] double asNumber(double def = 0.0) const {
    return type_ == Type::Number ? n_ : def;
  }
  [[nodiscard]] const std::string& asString() const { return s_; }

  [[nodiscard]] const std::vector<Json>& items() const { return arr_; }
  [[nodiscard]] std::size_t size() const {
    return type_ == Type::Array ? arr_.size()
                                : (type_ == Type::Object ? obj_.size() : 0);
  }

  Json& push(Json v) {
    if (type_ != Type::Array) {
      type_ = Type::Array;
      arr_.clear();
    }
    arr_.push_back(std::move(v));
    return arr_.back();
  }

  const Json* find(const std::string& key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& kv : obj_)
      if (kv.first == key) return &kv.second;
    return nullptr;
  }
  bool has(const std::string& key) const { return find(key) != nullptr; }

  // Object insertion; converts the value to an object on first use.
  Json& operator[](const std::string& key) {
    if (type_ != Type::Object) {
      type_ = Type::Object;
      obj_.clear();
    }
    for (auto& kv : obj_)
      if (kv.first == key) return kv.second;
    obj_.emplace_back(key, Json());
    return obj_.back().second;
  }

  // Convenience getters that tolerate missing keys.
  [[nodiscard]] double numOr(const std::string& key, double def = 0.0) const {
    const Json* v = find(key);
    return v != nullptr ? v->asNumber(def) : def;
  }
  [[nodiscard]] std::string strOr(const std::string& key,
                                  const std::string& def = {}) const {
    const Json* v = find(key);
    return (v != nullptr && v->isString()) ? v->asString() : def;
  }
  [[nodiscard]] bool boolOr(const std::string& key, bool def = false) const {
    const Json* v = find(key);
    return v != nullptr ? v->asBool(def) : def;
  }

  [[nodiscard]] std::string dump(int indent = -1) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
  }

  static Json parse(const std::string& text);

 private:
  void dumpTo(std::string& out, int indent, int level) const;
  static void indentTo(std::string& out, int n) {
    for (int i = 0; i < n; ++i) out.push_back(' ');
  }

  Type type_ = Type::Null;
  bool b_ = false;
  double n_ = 0.0;
  std::string s_;
  std::vector<Json> arr_;
  std::vector<std::pair<std::string, Json>> obj_;
};

// ---- parser -------------------------------------------------------------

class JsonParser {
 public:
  explicit JsonParser(const std::string& s) : s_(s) {}

  Json parse() {
    Json v = parseValue();
    skipWs();
    if (pos_ != s_.size()) fail("trailing characters");
    return v;
  }

 private:
  [[noreturn]] void fail(const std::string& msg) const {
    throw std::runtime_error("JSON parse error at offset " +
                             std::to_string(pos_) + ": " + msg);
  }
  void skipWs() {
    while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' ||
                                s_[pos_] == '\n' || s_[pos_] == '\r'))
      ++pos_;
  }
  char peek() {
    skipWs();
    if (pos_ >= s_.size()) fail("unexpected end");
    return s_[pos_];
  }
  void expect(char c) {
    if (peek() != c) fail(std::string("expected '") + c + "'");
    ++pos_;
  }

  Json parseValue() {
    switch (peek()) {
      case '{':
        return parseObject();
      case '[':
        return parseArray();
      case '"':
        return Json(parseString());
      case 't':
        literal("true");
        return Json(true);
      case 'f':
        literal("false");
        return Json(false);
      case 'n':
        literal("null");
        return Json();
      default:
        return Json(parseNumber());
    }
  }

  void literal(const char* lit) {
    const std::string l(lit);
    if (s_.compare(pos_, l.size(), l) != 0) fail("invalid literal");
    pos_ += l.size();
  }

  Json parseObject() {
    expect('{');
    Json v = Json::object();
    if (peek() == '}') {
      ++pos_;
      return v;
    }
    while (true) {
      const std::string key = parseString();
      expect(':');
      v[key] = parseValue();
      const char c = peek();
      if (c == ',') {
        ++pos_;
        continue;
      }
      if (c == '}') {
        ++pos_;
        break;
      }
      fail("expected ',' or '}'");
    }
    return v;
  }

  Json parseArray() {
    expect('[');
    Json v = Json::array();
    if (peek() == ']') {
      ++pos_;
      return v;
    }
    while (true) {
      v.push(parseValue());
      const char c = peek();
      if (c == ',') {
        ++pos_;
        continue;
      }
      if (c == ']') {
        ++pos_;
        break;
      }
      fail("expected ',' or ']'");
    }
    return v;
  }

  double parseNumber() {
    skipWs();
    const std::size_t start = pos_;
    while (pos_ < s_.size()) {
      const char c = s_[pos_];
      if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' ||
          c == 'e' || c == 'E')
        ++pos_;
      else
        break;
    }
    if (start == pos_) fail("expected a value");
    char* end = nullptr;
    const std::string tok = s_.substr(start, pos_ - start);
    const double d = std::strtod(tok.c_str(), &end);
    if (end != tok.c_str() + tok.size()) fail("invalid number");
    return d;
  }

  std::string parseString() {
    expect('"');
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) fail("unterminated string");
      const char c = s_[pos_++];
      if (c == '"') return out;
      if (c != '\\') {
        out.push_back(c);
        continue;
      }
      if (pos_ >= s_.size()) fail("unterminated escape");
      const char e = s_[pos_++];
      switch (e) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          if (pos_ + 4 > s_.size()) fail("invalid \\u escape");
          unsigned code = 0;
          for (int k = 0; k < 4; ++k) {
            const char h = s_[pos_++];
            code <<= 4;
            if (h >= '0' && h <= '9')
              code |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f')
              code |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F')
              code |= static_cast<unsigned>(h - 'A' + 10);
            else
              fail("invalid \\u escape");
          }
          if (code < 0x80) {
            out.push_back(static_cast<char>(code));
          } else if (code < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          } else {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
          }
          break;
        }
        default:
          fail("invalid escape");
      }
    }
  }

  const std::string& s_;
  std::size_t pos_ = 0;
};

inline void escapeString(std::string& out, const std::string& s) {
  out.push_back('"');
  for (char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          static const char* hex = "0123456789abcdef";
          out += "\\u00";
          out.push_back(hex[(c >> 4) & 0xF]);
          out.push_back(hex[c & 0xF]);
        } else {
          out.push_back(c);
        }
    }
  }
  out.push_back('"');
}

inline void Json::dumpTo(std::string& out, int indent, int level) const {
  const bool pretty = indent >= 0;
  switch (type_) {
    case Type::Null:
      out += "null";
      break;
    case Type::Bool:
      out += b_ ? "true" : "false";
      break;
    case Type::Number:
      out += csolve::jnum(n_);
      break;
    case Type::String:
      escapeString(out, s_);
      break;
    case Type::Array: {
      if (arr_.empty()) {
        out += "[]";
        break;
      }
      out.push_back('[');
      if (pretty) out.push_back('\n');
      for (std::size_t i = 0; i < arr_.size(); ++i) {
        if (pretty) indentTo(out, level + indent);
        arr_[i].dumpTo(out, indent, level + indent);
        if (i + 1 < arr_.size()) out.push_back(',');
        if (pretty) out.push_back('\n');
      }
      if (pretty) indentTo(out, level);
      out.push_back(']');
      break;
    }
    case Type::Object: {
      if (obj_.empty()) {
        out += "{}";
        break;
      }
      out.push_back('{');
      if (pretty) out.push_back('\n');
      for (std::size_t i = 0; i < obj_.size(); ++i) {
        if (pretty) indentTo(out, level + indent);
        escapeString(out, obj_[i].first);
        out.push_back(':');
        if (pretty) out.push_back(' ');
        obj_[i].second.dumpTo(out, indent, level + indent);
        if (i + 1 < obj_.size()) out.push_back(',');
        if (pretty) out.push_back('\n');
      }
      if (pretty) indentTo(out, level);
      out.push_back('}');
      break;
    }
  }
}

inline Json Json::parse(const std::string& text) {
  return JsonParser(text).parse();
}

// Build an array of numbers (NaN/Inf serialize as JSON null via jnum).
inline Json numberArray(const std::vector<double>& v) {
  Json a = Json::array();
  for (double x : v) a.push(x);
  return a;
}

}  // namespace webui
