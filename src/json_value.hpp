// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Шмирко Константин Александрович <kshmirko@dvo.ru>
#pragma once

// Minimal JSON value shared by the data layer (measurement/result I/O) and the
// web UI (API request/response bodies). It is deliberately small and
// self-contained (no third-party dependency); number formatting reuses
// csolve::jnum for shortest round-trip output and "null" for NaN/Inf, which is
// exactly what Plotly expects for gaps.

#include <cstddef>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace csolve {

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

  static Json array();
  static Json object();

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

  Json& push(Json v);

  const Json* find(const std::string& key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& kv : obj_)
      if (kv.first == key) return &kv.second;
    return nullptr;
  }
  bool has(const std::string& key) const { return find(key) != nullptr; }

  // Object insertion; converts the value to an object on first use.
  Json& operator[](const std::string& key);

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

  [[nodiscard]] std::string dump(int indent = -1) const;

  static Json parse(const std::string& text);

 private:
  void dumpTo(std::string& out, int indent, int level) const;

  Type type_ = Type::Null;
  bool b_ = false;
  double n_ = 0.0;
  std::string s_;
  std::vector<Json> arr_;
  std::vector<std::pair<std::string, Json>> obj_;
};

// Build an array of numbers (NaN/Inf serialize as JSON null via jnum).
Json numberArray(const std::vector<double>& v);

}  // namespace csolve