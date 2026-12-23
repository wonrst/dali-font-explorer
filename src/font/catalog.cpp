// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "catalog.h"
#include "profile.h"
#include <algorithm>
#include <clocale>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
namespace explorer
{
namespace
{
using Pattern = std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)>;
using Set = std::unique_ptr<FcFontSet, decltype(&FcFontSetDestroy)>;
const FcChar8* bytes(const std::string& s)
{
  return reinterpret_cast<const FcChar8*>(s.c_str());
}
std::string stringAt(FcPattern* p, const char* key, int i = 0)
{
  FcChar8* v = nullptr;
  return FcPatternGetString(p, key, i, &v) == FcResultMatch ? reinterpret_cast<char*>(v) : "";
}
int integer(FcPattern* p, const char* key, int fallback = 0)
{
  int v;
  return FcPatternGetInteger(p, key, 0, &v) == FcResultMatch ? v : fallback;
}
bool flag(FcPattern* p, const char* key)
{
  FcBool v;
  return FcPatternGetBool(p, key, 0, &v) == FcResultMatch && v;
}
std::string format(FcPattern* p, const std::string& spec)
{
  auto result = FcPatternFormat(p, bytes(spec));
  if (!result)
    return {};
  std::string value(reinterpret_cast<char*>(result));
  FcStrFree(result);
  return value;
}
Font readFont(FcPattern* p)
{
  Font f;
  FcPatternReference(p);
  f.pattern = {p, FcPatternDestroy};
  f.family = stringAt(p, FC_FAMILY);
  f.style = stringAt(p, FC_STYLE);
  f.file = stringAt(p, FC_FILE);
  f.format = stringAt(p, FC_FONTFORMAT);
  f.index = integer(p, FC_INDEX);
  f.variations = stringAt(p, FC_FONT_VARIATIONS);
  f.weight = integer(p, FC_WEIGHT, FC_WEIGHT_REGULAR);
  f.width = integer(p, FC_WIDTH, FC_WIDTH_NORMAL);
  f.slant = integer(p, FC_SLANT);
  f.mono = integer(p, FC_SPACING) >= FC_MONO;
  f.color = flag(p, FC_COLOR);
  f.variable = flag(p, FC_VARIABLE);
  return f;
}
} // namespace
bool Font::supports(int cp) const
{
  FcCharSet* cs = nullptr;
  return pattern && FcPatternGetCharSet(pattern.get(), FC_CHARSET, 0, &cs) == FcResultMatch &&
         FcCharSetHasChar(cs, cp);
}
bool Font::sameFace(const Font& other) const
{
  return std::tie(file, index, variable, variations) ==
         std::tie(other.file, other.index, other.variable, other.variations);
}
bool Font::language(const std::string& tag) const
{
  FcLangSet* ls = nullptr;
  return pattern && FcPatternGetLangSet(pattern.get(), FC_LANG, 0, &ls) == FcResultMatch &&
         FcLangSetHasLang(ls, bytes(tag)) != FcLangDifferentLang;
}
std::string Font::attribute(const char* key) const
{
  auto value = pattern ? explorer::format(pattern.get(), std::string("%{") + key + "}") : "";
  return value.empty() ? "Unset" : value;
}
std::string Font::languages() const
{
  return pattern ? explorer::format(pattern.get(), "%{lang}") : "";
}
std::string Font::id() const
{
  return file + " #" + std::to_string(index) + (variable ? " variable" : "") + " " + variations;
}
std::string Font::title() const
{
  return family + "  " + (style.empty() && variable ? "Variable" : style);
}
Config configuration(const std::string& path)
{
  if (path.empty())
    return Config(FcConfigReference(FcConfigGetCurrent()), FcConfigDestroy);
  Config cfg(FcConfigCreate(), FcConfigDestroy);
  const auto absolute = std::filesystem::absolute(path);
  if (!cfg || !std::filesystem::is_regular_file(absolute) ||
      !FcConfigParseAndLoad(cfg.get(), bytes(absolute.string()), FcTrue))
    throw std::runtime_error("Cannot load configuration: " + path);

  // Some versions return success even for malformed XML. A parsed file
  // registers a rule set, including when it supplies no font directories.
  std::set<std::string> parsed;
  FcConfigFileInfoIter it;
  FcConfigFileInfoIterInit(cfg.get(), &it);
  do
  {
    FcChar8* name = nullptr;
    FcBool enabled;
    if (!FcConfigFileInfoIterGet(cfg.get(), &it, &name, nullptr, &enabled))
      break;
    std::unique_ptr<FcChar8, decltype(&FcStrFree)> file(name, FcStrFree);
    if (enabled && name)
      parsed.emplace(reinterpret_cast<const char*>(name));
  } while (FcConfigFileInfoIterNext(cfg.get(), &it));
  for (auto& file : paths(FcConfigGetConfigFiles(cfg.get())))
    if (!parsed.count(file) && std::filesystem::is_regular_file(file))
      throw std::runtime_error("Cannot parse configuration: " + file);
  if (parsed.empty() || !FcConfigBuildFonts(cfg.get()))
    throw std::runtime_error("Cannot build configuration: " + path);
  return cfg;
}
// On Fontconfig 2.13 the file parser can accept a missing required include
// while the memory parser reports it. Never use this diagnostic config for
// matching: an in-memory document lacks the original relative path context.
bool checkConfigIncludes(const std::string& path)
{
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  auto size = input.tellg();
  if (size <= 0 || size > 4 * 1024 * 1024)
    return false;
  std::string xml(size, '\0');
  if (!input.seekg(0).read(xml.data(), size))
    return false;
  if (xml.find("<include") == std::string::npos)
    return true;
  Config probe(FcConfigCreate(), FcConfigDestroy);
  return probe && FcConfigParseAndLoadFromMemory(probe.get(), bytes(xml), FcTrue);
}
Catalog::Catalog(FcConfig* cfg)
{
  profile::Scope timer(profile::stats.catalog);
  std::set<std::string> seen;
  for (auto source : {FcSetSystem, FcSetApplication})
  {
    auto set = FcConfigGetFonts(cfg, source);
    for (int i = 0; set && i < set->nfont; ++i)
    {
      auto f = readFont(set->fonts[i]);
      if (!f.file.empty() && seen.insert(f.id()).second)
        fonts.push_back(std::move(f));
    }
  }
  std::sort(fonts.begin(), fonts.end(),
            [](const Font& a, const Font& b)
            {
              int da = abs(a.weight - FC_WEIGHT_REGULAR), db = abs(b.weight - FC_WEIGHT_REGULAR);
              return std::tie(a.family, da, a.slant, a.style, a.file, a.index) <
                     std::tie(b.family, db, b.slant, b.style, b.file, b.index);
            });
  keys.reserve(fonts.size());
  formats.reserve(fonts.size());
  for (auto& f : fonts)
  {
    keys.push_back(fold(format(f.pattern.get(), "%{family} %{style} %{file}")));
    formats.push_back(fold(f.format));
  }
}
namespace
{
bool weightMatches(const Font& f, int weight)
{
  FcRange* range = nullptr;
  double lo, hi;
  if (f.pattern && FcPatternGetRange(f.pattern.get(), FC_WEIGHT, 0, &range) == FcResultMatch &&
      FcRangeGetDouble(range, &lo, &hi))
    return lo <= weight && weight <= hi;
  return f.weight == weight;
}
} // namespace
std::vector<int> Catalog::find(const Filter& filter) const
{
  profile::Scope timer(profile::stats.search);
  auto query = fold(filter.search), type = fold(filter.format);
  int cp = parseCode(filter.character);
  std::vector<int> list;
  for (size_t i = 0; i < fonts.size(); ++i)
  {
    auto& f = fonts[i];
    if ((filter.weight >= 0 && !weightMatches(f, filter.weight)) || (filter.color && !f.color) ||
        (filter.variable && !f.variable) || (filter.mono && !f.mono) ||
        (!filter.character.empty() && (cp < 0 || !f.supports(cp))) ||
        (!filter.language.empty() && !f.language(filter.language)) ||
        (!type.empty() && formats[i].find(type) == std::string::npos) ||
        keys[i].find(query) == std::string::npos)
      continue;
    list.push_back(i);
  }
  return list;
}
namespace
{
// Keep individual values in pattern order. A comma can be part of a family name.
PatternData properties(FcPattern* p)
{
  PatternData data;
  FcPatternIter it;
  for (FcPatternIterStart(p, &it); FcPatternIterIsValid(p, &it);)
  {
    std::string name = FcPatternIterGetObject(p, &it);
    auto& values = data.fields[name];
    int count = FcPatternIterValueCount(p, &it);
    values.reserve(count);
    for (int i = 0; i < count; ++i)
    {
      FcValue value;
      FcValueBinding binding;
      if (FcPatternIterGetValue(p, &it, i, &value, &binding) != FcResultMatch)
        throw std::runtime_error("Cannot read property " + name);
      auto text = value.type == FcTypeString ? std::string(reinterpret_cast<const char*>(value.u.s))
                                             : format(p, "%{" + name + "[" + std::to_string(i) + "]}");
      values.push_back({std::move(text), value.type, binding});
    }
    if (!FcPatternIterNext(p, &it))
      break;
  }
  return data;
}
} // namespace
const PatternValues& PatternData::values(const std::string& name) const
{
  static const PatternValues empty;
  auto it = fields.find(name);
  return it == fields.end() ? empty : it->second;
}
std::string PatternData::text(const std::string& name) const
{
  std::string result;
  for (auto& item : values(name))
  {
    if (!result.empty())
      result += ",";
    result += item.text;
  }
  return result.empty() ? "—" : result;
}

int Match::firstFcHit(int cp) const
{
  auto it = std::find_if(sorted.begin(), sorted.end(), [cp](const auto& f) { return f.supports(cp); });
  return it == sorted.end() ? -1 : int(it - sorted.begin());
}
size_t Match::missingCount(const std::vector<Point>& points)
{
  // Only Coverage needs the union. Keep the ordered list for per-row ranks.
  if (!coverage)
  {
    decltype(coverage) all(FcCharSetCreate(), FcCharSetDestroy);
    if (!all)
      throw std::bad_alloc();
    for (const auto& font : sorted)
    {
      FcCharSet* cs = nullptr;
      FcBool changed;
      if (FcPatternGetCharSet(font.pattern.get(), FC_CHARSET, 0, &cs) == FcResultMatch &&
          !FcCharSetMerge(all.get(), cs, &changed))
        throw std::bad_alloc();
    }
    coverage = std::move(all);
  }
  return std::count_if(points.begin(), points.end(),
                       [&](auto& p) { return !FcCharSetHasChar(coverage.get(), p.cp); });
}
Match match(FcConfig* cfg, const Request& req, bool full)
{
  profile::checkpoint();
  profile::Scope timer(profile::stats.matching);
  Pattern p(FcPatternCreate(), FcPatternDestroy);
  if (!p)
    throw std::bad_alloc();
  if (!req.family.empty())
    FcPatternAddString(p.get(), FC_FAMILY, bytes(req.family));
  if (!req.language.empty())
  {
    // FcNameParse (including fc-match) encodes lang as a langset. String values can rank differently.
    std::unique_ptr<FcLangSet, decltype(&FcLangSetDestroy)> lang(FcLangSetCreate(), FcLangSetDestroy);
    if (!lang || !FcLangSetAdd(lang.get(), bytes(req.language)) ||
        !FcPatternAddLangSet(p.get(), FC_LANG, lang.get()))
      throw std::runtime_error("Cannot add language");
  }
  if (req.weight >= 0)
    FcPatternAddInteger(p.get(), FC_WEIGHT, req.weight);
  if (req.slant >= 0)
    FcPatternAddInteger(p.get(), FC_SLANT, req.slant);
  if (req.width >= 0)
    FcPatternAddInteger(p.get(), FC_WIDTH, req.width);
  if (req.pixels > 0)
    FcPatternAddDouble(p.get(), FC_PIXEL_SIZE, req.pixels);
  if (req.charset)
  {
    std::unique_ptr<FcCharSet, decltype(&FcCharSetDestroy)> cs(FcCharSetCreate(), FcCharSetDestroy);
    for (auto c : decode(req.text))
      FcCharSetAddChar(cs.get(), c.cp);
    FcPatternAddCharSet(p.get(), FC_CHARSET, cs.get());
  }
  Match m;
  if (full)
    m.stages.push_back(properties(p.get()));
  if (!FcConfigSubstitute(cfg, p.get(), FcMatchPattern))
    throw std::runtime_error("FcConfigSubstitute failed");
  if (full)
    m.stages.push_back(properties(p.get()));
  FcDefaultSubstitute(p.get());
  if (full)
    m.stages.push_back(properties(p.get()));
  FcResult result;
  Pattern best(FcFontMatch(cfg, p.get(), &result), FcPatternDestroy);
  if (best)
  {
    m.best = readFont(best.get());
    if (full)
      m.stages.push_back(properties(best.get()));
  }
  if (!full)
    return m;
  // A newer request may have arrived during substitution or FcFontMatch.
  profile::checkpoint();
  Set sorted(FcFontSort(cfg, p.get(), req.trim, nullptr, &result), FcFontSetDestroy);
  if (sorted)
    for (int i = 0; i < sorted->nfont; ++i)
      m.sorted.push_back(readFont(sorted->fonts[i]));
  return m;
}
std::vector<std::string> paths(FcStrList* values)
{
  std::unique_ptr<FcStrList, decltype(&FcStrListDone)> list(values, FcStrListDone);
  std::vector<std::string> result;
  if (list)
    while (auto s = FcStrListNext(list.get()))
      result.emplace_back(reinterpret_cast<char*>(s));
  return result;
}
Rows environment(FcConfig* cfg)
{
  auto count = [cfg](FcSetName set)
  {
    auto p = FcConfigGetFonts(cfg, set);
    return std::to_string(p ? p->nfont : 0);
  };
  int v = FcGetVersion();
  Rows out = {{"Fontconfig", std::to_string(v / 10000) + "." + std::to_string(v % 10000 / 100) + "." +
                                 std::to_string(v % 100)},
              {"LC_CTYPE", std::setlocale(LC_CTYPE, nullptr)},
              {"System patterns", count(FcSetSystem)},
              {"App patterns", count(FcSetApplication)}};
  for (auto k : {"LANG", "LANGUAGE", "LC_ALL", "FC_LANG", "FONTCONFIG_FILE", "FONTCONFIG_PATH",
                 "FONTCONFIG_SYSROOT", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME"})
    out.emplace_back(k, getenv(k) ? getenv(k) : "Unset");
  for (auto& d : paths(FcConfigGetFontDirs(cfg)))
    out.emplace_back("Font directory", d);
  for (auto& d : paths(FcConfigGetCacheDirs(cfg)))
    out.emplace_back("Cache directory", d);
  for (auto& d : paths(FcConfigGetConfigDirs(cfg)))
    out.emplace_back("Config directory", d);
  return out;
}
} // namespace explorer
