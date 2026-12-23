// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "unicode/unicode.h"
#include <fontconfig/fontconfig.h>
#include <map>
#include <memory>
#include <optional>
namespace explorer
{
struct Font
{
  std::string family, style, file, format, variations;
  int index = 0, weight = FC_WEIGHT_REGULAR, width = FC_WIDTH_NORMAL, slant = FC_SLANT_ROMAN;
  bool mono = false, color = false, variable = false;
  std::shared_ptr<FcPattern> pattern;
  bool supports(int cp) const;
  bool sameFace(const Font&) const;
  bool language(const std::string& tag) const;
  std::string languages() const;
  std::string attribute(const char* key) const;
  std::string id() const;
  std::string title() const;
};
struct Filter
{
  std::string search, format, language, character;
  bool mono = false, color = false, variable = false;
  int weight = -1;
};
struct Catalog
{
  explicit Catalog(FcConfig* config);
  std::vector<Font> fonts;
  std::vector<std::string> keys, formats;
  std::vector<int> find(const Filter&) const;
};
using Config = std::unique_ptr<FcConfig, decltype(&FcConfigDestroy)>;
Config configuration(const std::string& path = {});
bool checkConfigIncludes(const std::string& path);
struct Request
{
  std::string family, language, text;
  int weight = 80, width = 100, slant = 0, pixels = 32;
  bool charset = false, trim = true;
};
struct PatternValue
{
  std::string text;
  FcType type;
  FcValueBinding binding;
  bool operator==(const PatternValue& other) const
  {
    return type == other.type && binding == other.binding && text == other.text;
  }
};
using PatternValues = std::vector<PatternValue>;
struct PatternData
{
  std::map<std::string, PatternValues> fields;
  const PatternValues& values(const std::string& name) const;
  std::string text(const std::string& name) const;
};
struct Match
{
  std::vector<PatternData> stages;
  Font best;
  std::vector<Font> sorted;
  int firstFcHit(int cp) const;
  size_t missingCount(const std::vector<Point>&);

private:
  std::unique_ptr<FcCharSet, decltype(&FcCharSetDestroy)> coverage{nullptr, FcCharSetDestroy};
};
Match match(FcConfig*, const Request&, bool full = true);
std::vector<std::string> paths(FcStrList*);
Rows environment(FcConfig*);
} // namespace explorer
