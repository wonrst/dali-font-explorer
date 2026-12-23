// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "matching.h"
#include <algorithm>

namespace explorer
{
namespace
{
constexpr const char* stages[] = {"Original request", "Configuration", "Defaults", "Best match"};
constexpr const char* api[] = {"FcPattern", "FcConfigSubstitute()", "FcDefaultSubstitute()", "FcFontMatch()"};
string binding(FcValueBinding b)
{
  return b == FcValueBindingStrong ? "strong" : b == FcValueBindingWeak ? "weak" : "same";
}

Ranks order(const PatternValues& from, const PatternValues& to)
{
  return compareRanks(from, to, [](const auto& v) -> const string& { return v.text; });
}
string describe(const PatternValues& values)
{
  if (values.empty())
    return "Unset\n";
  string result;
  int i = 0;
  for (auto& v : values)
    result += to_string(++i) + ". " + valueInfo(v) + "\n";
  return result;
}
string transition(const string& name, const PatternValues& a, const PatternValues& b)
{
  string out = name + "    /    " + propertyChange(a, b) + "\nBefore\n" + describe(a) + "\nAfter\n";
  if (name != FC_FAMILY || b.empty())
    return out + describe(b);
  auto change = order(a, b);
  for (size_t i = 0; i < b.size(); ++i)
  {
    int old = change.previous[i];
    out += to_string(i + 1) + ". " + valueInfo(b[i]) +
           (old ? "   (was " + to_string(old) + ")" : "   (added)") + "\n";
  }
  return out;
}
string stageText(const PatternData& stage, size_t index)
{
  string result = string(stages[index]) + "    /    " + api[index] + "\n";
  for (auto& [key, values] : stage.fields)
    result += key + "\n" + describe(values);
  return result;
}

std::vector<string> keys(const std::vector<PatternData>& data)
{
  std::set<string> all;
  for (auto& stage : data)
    for (auto& item : stage.fields)
      all.insert(item.first);
  std::vector<string> names{FC_FAMILY, FC_LANG,    FC_WEIGHT, FC_WIDTH, FC_SLANT, FC_PIXEL_SIZE,
                            FC_SIZE,   FC_CHARSET, FC_FILE,   FC_INDEX, FC_STYLE, FC_FONT_VARIATIONS};
  for (auto& name : names)
    all.erase(name);
  names.insert(names.end(), all.begin(), all.end());
  return names;
}

void patterns(Frame& f, Rect r, const Match& m)
{
  int label = 125, col = (r.w - label - 12) / 4;
  f.text({r.x, r.y, label, 40}, "Property", 13, dim, true);
  for (size_t i = 0; i < m.stages.size(); ++i)
  {
    int x = r.x + label + int(i) * col;
    f.text({x, r.y, col - 5, 23}, stages[i], 14, accent, true);
    f.text({x, r.y + 23, col - 5, 21}, api[i], 12, dim);
    f.inspect({x, r.y, col - 5, 44}, stages[i], stageText(m.stages[i], i));
  }
  if (!m.best.pattern)
    f.text({r.x + label + 3 * col, r.y, col, 42}, "No match", 14, warning);
  r.y += 51;
  r.h -= 51;
  auto names = keys(m.stages);
  int count = r.h / 43;
  int start = f.scroll(r, "pattern", names.size(), count);
  for (int j = start; j < std::min(int(names.size()), start + count); ++j)
  {
    auto& key = names[j];
    int y = r.y + (j - start) * 43;
    f.box({r.x, y + 42, r.w - 12, 1}, line);
    f.text({r.x, y, label - 4, 42}, key, 13, dim);
    for (size_t i = 0; i < m.stages.size(); ++i)
    {
      auto& stage = m.stages[i];
      auto& b = stage.values(key);
      auto& a = i ? m.stages[i - 1].values(key) : b;
      int x = r.x + label + int(i) * col;
      bool changed = a != b;
      f.text({x, y, col - 8, changed ? 22 : 42}, stage.text(key), 13, changed ? accent : fg);
      if (changed)
        f.text({x, y + 21, col - 8, 20}, propertyChange(a, b), 12, blue, true);
      if (!a.empty() || !b.empty())
        f.inspect({x, y, col - 6, 42}, key, i ? transition(key, a, b) : key + "\n" + describe(b));
    }
  }
}

void summary(Frame& f, Rect r, const Match& m)
{
  auto& request = m.stages[0];
  int left = r.x + 222, width = r.w - 222, y = r.y;
  auto stage = [&](int i, int height)
  {
    f.box({r.x, y, r.w, height}, panel, radius);
    f.box({r.x + 12, y + 14, 32, 28}, selected, radius);
    f.text({r.x + 12, y + 14, 32, 28}, "0" + to_string(i + 1), 13, accent, true, true);
    f.text({r.x + 55, y + 9, 163, 26}, stages[i], 15, fg, true);
    f.text({r.x + 55, y + 34, 164, 22}, api[i], 12, dim);
    if (i < int(m.stages.size()))
      f.inspect({r.x, y, 215, height}, stages[i], stageText(m.stages[i], i));
  };
  stage(0, 75);
  f.text({left, y + 7, width - 15, 30},
         request.text(FC_FAMILY) + "    /    " + (f.s["lang"].empty() ? "Language omitted" : f.s["lang"]) +
             "    /    " + request.text(FC_PIXEL_SIZE) + " px",
         16, fg, true);
  f.text({left, y + 37, width - 15, 27},
         "Weight " + request.text(FC_WEIGHT) + "     Width " + request.text(FC_WIDTH) + "     Slant " +
             request.text(FC_SLANT) + "     Charset " + (f.s.on("charset") ? "on" : "off"),
         14, dim);
  y += 83;
  auto names = keys(m.stages);
  for (int i = 1; i <= 2; ++i)
  {
    auto& a = m.stages[i - 1];
    auto& b = m.stages[i];
    auto& before = a.values(FC_FAMILY);
    auto& after = b.values(FC_FAMILY);
    string changes, other;
    int more = 0;
    for (auto& key : names)
    {
      auto& from = a.values(key);
      auto& to = b.values(key);
      if (key == FC_FAMILY || from == to)
        continue;
      other += transition(key, from, to) + "\n";
      if (key != FC_LANG && key != FC_WEIGHT && key != FC_WIDTH && key != FC_SLANT && key != FC_SIZE &&
          key != FC_PIXEL_SIZE)
      {
        ++more;
        continue;
      }
      if (!changes.empty())
        changes += "     •     ";
      changes += key + "  " +
                 (from.empty()                 ? b.text(key) + " added"
                  : to.empty()                 ? "removed"
                  : a.text(key) == b.text(key) ? propertyChange(from, to)
                                               : a.text(key) + " → " + b.text(key));
    }
    if (more)
      changes += (changes.empty() ? "" : "     •     ") + to_string(more) +
                 (changes.empty() ? " properties changed" : " other changes") + "   ›";
    bool priority = before != after;
    int height = priority && !changes.empty() ? 107 : 76;
    stage(i, height);
    int pos = y + 8;
    if (priority)
    {
      auto delta = order(before, after);
      string lead = "Family priority    " + to_string(before.size()) + " → " + to_string(after.size()) +
                    "     /     " + to_string(delta.added) + " added, " + to_string(delta.removed) + " removed";
      if (delta.reordered)
        lead += "   •   Reordered";
      else if (!delta.added && !delta.removed)
        lead += "   •   " + propertyChange(before, after);
      auto original = std::find(delta.previous.begin(), delta.previous.end(), 1);
      if (i == 1 && original != delta.previous.end())
        lead += "     /     Request at #" + to_string(1 + (original - delta.previous.begin()));
      f.text({left, pos, width - 15, 27}, lead, 14, accent, true);
      string first;
      for (size_t j = 0; j < std::min<size_t>(after.size(), 3); ++j)
        first += (j ? "       " : "") + to_string(j + 1) + ".  " + after[j].text;
      f.text({left, pos + 29, width - 15, 27}, first, 14, fg);
      f.inspect({left, pos, width - 15, 56}, "Family priority", transition(FC_FAMILY, before, after));
      pos += 31;
    }
    if (!changes.empty())
    {
      Rect cell{left, pos + (priority ? 30 : 0), width - 15, priority ? 30 : 57};
      f.text(cell, changes, 14, fg);
      f.inspect(cell, "Property changes", other);
    }
    else if (!priority)
      f.text({left, pos, width - 15, 57}, "No property changes", 14, dim);
    y += height + 8;
  }
  stage(3, 80);
  if (m.best.pattern)
  {
    auto& best = m.best;
    f.text({left, y + 8, width - 15, 30}, best.title() + "    /    Face #" + to_string(best.index), 16, accent,
           true);
    f.text({left, y + 39, width - 15, 26}, best.file, 14, dim);
    f.inspect({left, y, width - 15, 77}, "Best match", best.title() + "\n" + best.id());
  }
  else
    f.text({left, y, width - 15, 80}, "No match in this configuration", 15, warning, true);
  f.text({r.x, y + 86, r.w, 27},
         "Select a stage or change for details. Family priority is a pattern property. See Candidates for the "
         "FcFontSort order.",
         13, dim);
}
} // namespace

string valueInfo(const PatternValue& v)
{
  static const char* types[] = {"void",   "integer", "double", "string",  "bool",
                                "matrix", "charset", "face",   "langset", "range"};
  string type = v.type >= FcTypeVoid && v.type <= FcTypeRange ? types[v.type] : "unknown";
  return v.text + "    [" + type + ", " + binding(v.binding) + "]";
}
string propertyChange(const PatternValues& a, const PatternValues& b)
{
  if (a == b)
    return "Unchanged";
  if (a.empty())
    return "Added";
  if (b.empty())
    return "Removed";
  if (std::equal(a.begin(), a.end(), b.begin(), b.end(), [](auto& x, auto& y) { return x.text == y.text; }))
  {
    bool type = false, binding = false;
    for (size_t i = 0; i < a.size(); ++i)
    {
      type |= a[i].type != b[i].type;
      binding |= a[i].binding != b[i].binding;
    }
    return type && binding ? "Type + binding changed" : type ? "Type changed" : "Binding changed";
  }
  if (a.size() == 1 || b.size() == 1)
    return "Changed";
  auto delta = order(a, b);
  if (delta.reordered)
    return delta.added || delta.removed ? "Changed + reordered" : "Reordered";
  return "Changed";
}
string patternReport(const Match& m)
{
  string result;
  for (size_t i = 0; i < m.stages.size(); ++i)
    result += "\n" + stageText(m.stages[i], i);
  if (!m.best.pattern)
    result += "\nBest match    /    No match\n";
  return result;
}
void reportButton(Frame& f, Rect r)
{
  f.btn(r, "Full report", [](State& v) { v.choice = "report"; }, false, "View and copy all analysis data");
}
void pipeline(Frame& f, Rect r, const Match& m)
{
  bool full = f.s.on("pattern");
  f.btn({r.x, r.y, 107, 32}, "Summary", [](State& v) { v.toggles.erase("pattern"); }, !full);
  f.btn({r.x + 113, r.y, 119, 32}, "Full pattern", [](State& v) { v.toggles.insert("pattern"); }, full);
  Rect source{r.x + 250, r.y, r.w - 396, 32};
  string name = f.s.configPath.empty() ? "System" : "Custom    /    " + f.s.configPath;
  f.text(source,
         full ? "Changes are relative to the previous stage. Select a value for details."
              : "Matching pipeline    /    " + name,
         13, dim);
  reportButton(f, {r.x + r.w - 125, r.y, 125, 32});
  r.y += 43;
  r.h -= 43;
  if (full)
    patterns(f, r, m);
  else
    summary(f, r, m);
}
} // namespace explorer
