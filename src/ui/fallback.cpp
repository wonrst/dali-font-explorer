// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "workspace.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
namespace explorer
{
namespace
{
Request request(Frame& f)
{
  auto& s = f.s;
  return {s["family"],
          s["lang"],
          s["text"],
          integer(s["weight"], 0, 1000, "Weight"),
          integer(s["width"], 1, 1000, "Width"),
          integer(s["slant"], 0, 110, "Slant"),
          f.size(),
          s.on("charset"),
          s.on("trim")};
}
string matchKeyFor(const string& path, const Request& req)
{
  // Length-prefix user strings so XML paths, pasted text and tags cannot collide.
  auto field = [](const string& value) { return to_string(value.size()) + ":" + value; };
  return field(path) + field(req.family) + field(req.language) + to_string(req.weight) + "," +
         to_string(req.width) + "," + to_string(req.slant) + "," + to_string(req.pixels) + "," +
         to_string(req.trim) + (req.charset ? "C" + req.text : "N");
}
void controls(Frame& f, Rect r)
{
  int x = r.x, y = r.y, w = r.w;
  f.field({x, y, w - 657, 35}, "family", "Family / alias");
  f.btn(
      {x + w - 651, y, 36, 35}, "⌄",
      [](State& v)
      {
        v.choice = "family";
        v["choice"] = "";
        v.first["choice"] = 0;
      },
      false, "Choose installed family");
  x += w - 600;
  for (auto k : {"weight", "width", "slant"})
  {
    f.text({x, y, 55, 35}, k, 13, dim);
    f.field({x + 54, y, 59, 35}, k, k);
    x += 121;
  }
  f.toggle({x + 4, y, 109, 35}, "Charset", "charset");
  f.toggle({x + 121, y, 111, 35}, "Trim", "trim");
}
string identity(const Font& a)
{
  return a.title() + "   /   " + a.id();
}
unsigned tint(int rank)
{

  return rank < 0 ? warning : runs[rank % 7];
}
std::vector<string> configFiles(FcConfig* cfg)
{
  auto files = paths(FcConfigGetConfigFiles(cfg));
  // Fontconfig may include the directories it traversed alongside XML file paths.
  files.erase(std::remove_if(files.begin(), files.end(),
                             [](const auto& path)
                             {
                               std::error_code ec;
                               return std::filesystem::is_directory(path, ec);
                             }),
              files.end());
  return files;
}
void pipeline(Frame& f, Rect r, const Match& m)
{
  static const char* stages[] = {"Original request", "FcConfigSubstitute", "FcDefaultSubstitute",
                                 "FcFontMatch"};
  int cw = (r.w - 112) / 4;
  for (size_t i = 0; i < m.stages.size(); ++i)
  {
    auto& rows = m.stages[i];
    int x = r.x + 110 + i * cw;
    f.text({x, r.y, cw - 4, 36}, stages[i], 14, i == 3 ? accent : blue, true);
    f.inspect({x, r.y, cw - 4, 36}, stages[i], flatten(rows));
    int j = 0;
    for (auto& [k, v] : rows)
    {
      int y = r.y + 38 + j * 32;
      if (i == 0)
      {
        f.box({r.x, y + 31, r.w, 1}, line);
        f.text({r.x, y, 103, 31}, k, 13, dim);
      }
      bool changed = i && v != m.stages[i - 1][j].second;
      f.text({x, y, cw - 9, 31}, v, 13, changed ? accent : fg);
      f.inspect({x, y, cw - 9, 31}, k, v);
      ++j;
    }
  }
  f.text({r.x, r.y + 399, r.w, 30},
         "Changed properties are highlighted. Select any value or column heading to expand and copy.", 13, dim);
}
} // namespace
void Workspace::fallback(Frame& f, Rect r)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  profile::Scope timer(profile::stats.fallback);
  controls(f, r);
  y += 44;
  f.tabs({x, y, w, 39}, {"Candidates", "Pipeline", "Reference", "Languages", "Configurations"});
  y += 50;
  int h = r.y + r.h - y;
  int t = s.tab[Fallback];
  if (t == 3)
  {
    f.field({x, y, w - 160, 35}, "compare", "Comma-separated languages; default omits lang");
    f.btn({x + w - 151, y, 151, 35}, "CJK sample",
          [](State& v)
          {
            v["text"] = "骨 直 令 返 海 道";
            v.reset("text");
          });
    y += 45;
    h -= 45;
  }
  auto req = request(f);
  if (t >= 3)
  {
    compare(f, {x, y, w, h}, req, t == 4);
    return;
  }
  auto key = matchKeyFor(s.configPath, req);
  if (key != matchKey)
  {
    matched = match(current(s), req);
    matchKey = key;
    s.candidate = 0;
    s.first["candidates"] = 0;
  }
  else
    ++profile::stats.matchHits;
  auto& m = matched;
  if (t == 1)
  {
    pipeline(f, {x, y, w, h}, m);
    return;
  }
  if (!m.best.pattern)
    throw std::runtime_error("No best match for this configuration");
  auto open = [this, &f](const Font& a)
  {
    auto id = a.id();
    if (extra.size() >= 96 && !extra.count(id))
    {
      auto oldest = extra.begin();
      if (oldest->first == f.s.fontId)
        ++oldest;
      extra.erase(oldest);
    }
    extra[id] = a;
    return [id](State& v)
    {
      v.chooseFont(id);
      v.go(Fonts);
    };
  };
  f.text({x, y, 122, 34}, "FcFontMatch", 14, accent, true);
  f.text({x + 124, y, w - 265, 34}, identity(m.best), 15, fg, true);
  f.inspect({x + 124, y, w - 265, 34}, "Best", identity(m.best));
  f.btn({x + w - 128, y, 128, 34}, "Open best  →", open(m.best));
  y += 47;
  h -= 47;
  auto points = decode(req.text);
  if (t == 2)
  {
    f.preview({x, y, w, 65}, req.family, req.weight, req.width, req.slant, {panel, fg});
    y += 68;
    f.text({x, y, w, 27}, "DALi Label   /   System configuration • resolved faces unavailable", 13, blue);
    y += 35;
    f.text({x, y, w, 30},
           "Reference fallback   /   First FcFontSort charset hit per scalar. Sequence shaping is not implied.",
           14, dim);
    y += 35;
    h -= 138;
    int n = h / 34, start = f.scroll({x, y, w, h}, "runs", points.size(), n);
    for (int i = start; i < std::min(int(points.size()), start + n); ++i)
    {
      int cp = points[i].cp, rank = m.reference(cp), a = y + (i - start) * 34;
      auto color = tint(rank);
      f.box({x, a + 4, 3, 24}, color);
      f.text({x + 11, a, 88, 32}, token(cp), 15, fg);
      f.text({x + 103, a, 88, 32}, code(cp), 13, dim);
      f.text({x + 196, a, 112, 32}, script(cp), 13, dim);
      f.text({x + 310, a, 100, 32}, rank < 0 ? "Missing" : rank == 0 ? "Primary" : "Fallback", 13, color, true);
      if (rank >= 0)
      {
        auto& font = m.sorted[rank];
        f.text({x + 413, a, w - 432, 32}, "#" + to_string(rank + 1) + "   " + identity(font), 14, color);
        f.hit({x, a, w - 12, 32}, open(font), identity(font));
      }
    }
    return;
  }
  int left = w * 57 / 100;
  f.text({x, y, left, 32},
         "FcFontSort   /   " + to_string(m.sorted.size()) + " candidates     •     Coverage by code point", 14,
         dim, true);
  y += 40;
  h -= 40;
  int n = h / 43, start = f.scroll({x, y, left, h}, "candidates", m.sorted.size(), n);
  f.recycle(start, std::min(n, int(m.sorted.size()) - start), 3);
  for (int i = start; i < std::min(int(m.sorted.size()), start + n); ++i)
  {
    auto& a = m.sorted[i];
    Rect row{x, y + (i - start) * 43, left - 10, 41};
    int covered = 0;
    for (auto p : points)
      covered += a.supports(p.cp);
    bool current = i == s.candidate;
    if (current)
    {
      f.box(row, selected, 4);
      f.box({x, row.y + 6, 3, 29}, accent, 1);
    }
    f.text({x + 7, row.y, 48, 41}, to_string(i + 1), 13, tint(i), true);
    f.text({x + 60, row.y, left - 203, 41}, a.title(), 14, current ? accent : fg, current);
    f.text({x + left - 142, row.y, 120, 41},
           (a.color ? "Color   " : "") + to_string(covered) + " / " + to_string(points.size()), 13, dim, false,
           true);
    f.hit(
        row,
        [i](State& v)
        {
          v.candidate = i;
          v.first["candidate"] = 0;
        },
        identity(a));
  }
  if (m.sorted.empty())
    return;
  s.candidate = std::clamp(s.candidate, 0, int(m.sorted.size()) - 1);
  auto& a = m.sorted[s.candidate];
  x += left + 16;
  w -= left + 16;
  f.text({x, y, w - 133, 34}, a.title(), 16, fg, true);
  f.btn({x + w - 125, y, 125, 34}, "Open face  →", open(a));
  Rows rows = {{"Rank", to_string(s.candidate + 1)},
               {"File", a.file},
               {"Index", to_string(a.index)},
               {"Languages", a.languages()},
               {"Color", a.color ? "Yes" : "No"}};
  string missing;
  for (auto p : points)
    if (!a.supports(p.cp))
      missing += code(p.cp) + " ";
  rows.emplace_back("Uncovered", missing.empty() ? "None" : missing);
  Face ft(a, req.pixels);
  Params params{};
  params.language = req.language;
  auto result = ft.preview(req.text, params);
  rows.emplace_back("HB glyphs",
                    to_string(result.glyphs.size()) + "   /   " + to_string(result.missing) + " missing");
  string ids;
  for (auto g : result.glyphs)
    ids += to_string(g.id) + " ";
  rows.emplace_back("Glyph IDs", ids);
  rows.emplace_back("HB language", ft.shape("", params).language);
  f.image({x, y + 48, w, 73}, render(ft, result, w, 73, {}));
  f.text({x, y + 123, w, 25}, "Candidate only   /   HarfBuzz  •  " + to_string(ft.pixels()) + " px", 13, dim);
  f.rows({x, y + 156, w, h - 156}, "candidate", rows, 105);
}
void Workspace::compare(Frame& f, Rect r, const Request& req, bool configs)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  auto tags = configs ? std::vector<string>{"System", "Custom"} : split(s["compare"], ',');
  if (configs && !custom)
  {
    f.btn({x, y, 284, 36}, "Load a custom configuration  →", [](State& v) { v.go(Configuration, 2); });
    return;
  }
  if (tags.empty())
    throw std::runtime_error("Enter comma-separated language tags");
  if (configs)
  {
    f.toggle({x, y, 174, 31}, "Compare aliases", "compareAliases");
    f.text({x + 187, y, w - 190, 31},
           "Compare substituted family and language priorities or the ranked fallback list", 13, dim);
    y += 42;
    r.h -= 42;
  }
  int shown = std::min(int(tags.size()), std::max(1, (r.h - 149) / 62));
  int start = f.scroll({x, y, w, shown * 62}, "languageRows", tags.size(), shown);
  s.langRow = configs ? 1 : std::clamp(s.langRow, 0, int(tags.size()) - 1);
  auto evaluate = [&](int i)
  {
    auto q = req;
    if (!configs)
      q.language = tags[i] == "default" ? "" : tags[i];
    const auto path = configs ? (i ? customPath : string{}) : s.configPath;
    auto key = matchKeyFor(path, q);
    auto it = comparisons.find(key);
    if (it != comparisons.end())
    {
      ++profile::stats.matchHits;
      return it->second;
    }
    profile::checkpoint();
    auto result =
        std::make_shared<const Match>(match(configs ? (i ? custom.get() : system.get()) : current(s), q));
    // Do not evict the two pinned results needed to compare a visible pair.
    size_t bytes = key.capacity() + sizeof(Match) + result->sorted.capacity() * sizeof(Font);
    for (auto& v : result->sorted)
      bytes += v.family.capacity() + v.style.capacity() + v.file.capacity() + v.format.capacity() +
               v.variations.capacity();
    for (auto& stage : result->stages)
      for (auto& row : stage)
        bytes += sizeof(row) + row.first.capacity() + row.second.capacity();
    constexpr size_t limit = 12 * 1024 * 1024;
    if (bytes <= limit)
    {
      if (comparisons.size() >= 12 || comparisonBytes + bytes > limit)
      {
        comparisons.clear();
        comparisonBytes = 0;
      }
      comparisons.emplace(std::move(key), result);
      comparisonBytes += bytes;
    }
    return result;
  };
  auto baseMatch = evaluate(0);
  auto selectedMatch = s.langRow == 0 ? baseMatch : evaluate(s.langRow);
  const auto& first = *baseMatch;
  const auto& chosen = *selectedMatch;
  string signature;
  for (int i = start == 0 ? 0 : -1; i < shown; ++i)
  {
    profile::checkpoint();
    int j = i < 0 ? 0 : i + start;
    auto tag = tags[j];
    auto held = j == 0 ? baseMatch : j == s.langRow ? selectedMatch : evaluate(j);
    const auto& m = *held;
    int pos = y + i * 62;
    Rect row{x, pos, w - 10, 58};
    if (i >= 0)
    {
      f.box(row, j == s.langRow ? selected : panel, 5);
      f.text({x + 9, pos, 97, 58}, tag, 14, accent, true);
      f.hit(
          row,
          [j](State& v)
          {
            v.langRow = j;
            v.first["order"] = 0;
          },
          identity(m.best));
    }
    if (!m.best.pattern)
    {
      if (i >= 0)
        f.text({x + 115, pos, w - 142, 58}, "No match", 14, warning);
      continue;
    }
    Face ft(m.best, req.pixels);
    Params p;
    p.language = configs ? req.language : tag == "default" ? "" : tag;
    auto shaped = ft.shape(req.text, p);
    string ids;
    for (auto& g : shaped.glyphs)
      ids += to_string(g.id) + "@" + number(g.ax / 64., 5) + " ";
    auto sig = m.best.id() + " " + ids;
    for (auto& g : shaped.glyphs)
      sig += " " + to_string(g.ay) + "," + to_string(g.dx) + "," + to_string(g.dy);
    if (j == 0)
      signature = sig;
    if (i < 0)
      continue;
    int a = w * 28 / 100;
    int specimen = std::clamp(w - 680, 190, 304);
    f.text({x + 110, pos, a, 28}, m.best.title(), 14, fg, true);
    f.text({x + 110, pos + 27, a, 25}, "#" + to_string(m.best.index) + "   " + m.best.file, 12, dim);
    f.inspect({x + 110, pos + 27, a, 25}, "File", m.best.id());
    f.image({x + 120 + a, pos + 4, specimen, 50}, render(ft, shaped, specimen, 50, {}));
    int x2 = x + a + specimen + 135;
    f.text({x2, pos, x + w - x2 - 15, 28},
           number(shaped.x / 64., 5) + " px   •   " +
               (j == 0             ? "Reference"
                : sig == signature ? "Same face & positions"
                                   : "Face or glyphs differ"),
           13, sig == signature ? dim : warning);
    f.text({x2, pos + 28, x + w - x2 - 15, 25}, ids, 13, blue);
    f.inspect({x2, pos + 28, x + w - x2 - 15, 25}, "Glyph ID @ advance (px)", ids);
  }
  y += shown * 62 + 6;
  if (configs && s.on("compareAliases"))
  {
    int col = (w - 18) / 2;
    for (int i = 0; i < 2; ++i)
    {
      const auto& rows = (i ? chosen : first).stages.at(1);
      int left = x + i * (col + 18);
      f.text({left, y, col, 29}, tags[i] + "   /   FcConfigSubstitute", 14, i ? accent : blue, true);
      Rows values = {{"Language", rows.at(1).second}};
      for (auto& family : (i ? chosen : first).families)
        values.emplace_back(to_string(values.size()), family);
      f.rows({left, y + 34, col, r.y + r.h - y - 34}, i ? "customAliases" : "systemAliases", values, 91);
    }
    return;
  }
  auto count = std::max(first.sorted.size(), chosen.sorted.size());
  int col = (w - 58) / 2;
  f.text({x, y, 56, 30}, "Rank", 13, dim);
  f.text({x + 57, y, col, 30}, tags[0] + "   /   " + to_string(first.sorted.size()) + " candidates", 14, blue,
         true);
  f.text({x + 57 + col, y, col, 30},
         tags[s.langRow] + "   /   " + to_string(chosen.sorted.size()) + " candidates", 14, accent, true);
  y += 34;
  int h = r.y + r.h - y, n = h / 31;
  int top = f.scroll({x, y, w, h}, "order", count, n);
  for (int i = top; i < std::min(int(count), top + n); ++i)
  {
    int a = y + (i - top) * 31;
    f.text({x, a, 50, 31}, to_string(i + 1), 13, dim);
    auto at = [&](auto& m) { return i < int(m.sorted.size()) ? identity(m.sorted[i]) : "—"; };
    auto u = at(first), v = at(chosen);
    for (int j = 0; j < 2; ++j)
    {
      Rect cell{x + 57 + col * j, a, col - 15, 31};
      f.text(cell, j ? v : u, 13, u == v ? dim : warning);
      f.inspect(cell, "Rank " + to_string(i + 1), j ? v : u);
    }
  }
}

void Workspace::config(Frame& f, Rect r)
{
  int x = r.x, y = r.y, w = r.w;
  auto& s = f.s;
  f.tabs({x, y, w, 38}, {"Environment", "Rule files", "Custom configuration"});
  y += 54;
  f.text({x, y, w - 316, 35}, s.configPath.empty() ? "System configuration" : s.configPath, 16, accent, true);
  f.btn(
      {x + w - 304, y, 133, 34}, "Use system",
      [](State& v)
      {
        v.configPath.clear();
        v.file.clear();
      },
      s.configPath.empty());
  f.btn({x + w - 162, y, 162, 34}, "Open fallback  →", [](State& v) { v.go(Fallback); });
  y += 50;
  if (s.tab[Configuration] == 2)
  {
    f.text({x, y, w, 32}, "Open a complete Fontconfig XML file in an isolated FcConfig", 17, fg, true);
    y += 42;
    f.field({x, y, w - 290, 36}, "config", "Absolute path to fonts.conf");
    f.btn({x + w - 280, y, 130, 36}, "Load & select",
          [](State& v)
          {
            if (v["config"].empty())
              throw std::invalid_argument("Enter a configuration path");
            v.configPath = v["config"];
            v.file.clear();
            ++v.reload;
          });
    f.btn({x + w - 140, y, 140, 36}, "Compare  →", [](State& v) { v.go(Fallback, 4); });
    y += 55;
    f.text({x, y, w, 29},
           "Read-only. Custom rules affect matching here and in Fallback. DALi and the installed font list "
           "keep the system configuration.",
           14, dim);
    y += 46;
    if (custom)
    {
      f.text({x, y, w, 32}, "Loaded   /   " + customPath, 14, blue, true);
      y += 44;
      f.rows({x, y, w, r.y + r.h - y}, "custom", environment(custom.get()), 185);
    }
    return;
  }
  auto cfg = current(s);
  if (s.tab[Configuration] == 0)
  {
    auto env = environment(cfg);
    env.insert(env.begin(), {"Configuration files", to_string(configFiles(cfg).size())});
    f.rows({x, y, w, r.y + r.h - y}, "environment", env, 205);
    return;
  }
  f.field({x, y, w / 2, 35}, "rules", "Search file names and rule text");
  f.text({x + w / 2 + 15, y, w / 2 - 15, 35}, "Text hits do not establish that a rule matched.", 13, dim);
  y += 50;
  if (files.empty() || !files.count(s.configPath))
  {
    files.clear();
    files[s.configPath] = configFiles(cfg);
  }
  auto query = fold(s["rules"]);
  auto read = [](const string& path)
  {
    std::ifstream in(path);
    std::vector<string> lines;
    if (!in)
      lines.emplace_back("Unreadable: " + path);
    size_t bytes = 0;
    for (string line; std::getline(in, line);)
    {
      bytes += line.size() + 1;
      if (bytes > 4 * 1024 * 1024)
      {
        lines.push_back("Display limit: 4 MiB");
        break;
      }
      lines.push_back(line);
    }
    return lines;
  };
  std::vector<string> hits;
  for (auto& file : files[s.configPath])
  {
    profile::checkpoint();
    if (query.empty() || fold(file).find(query) != string::npos)
      hits.push_back(file);
    else
      for (auto& l : read(file))
        if (fold(l).find(query) != string::npos)
        {
          hits.push_back(file);
          break;
        }
  }
  if (hits.empty())
  {
    f.text({x, y, w, 32}, "No matching files", 15, dim);
    return;
  }
  if (std::find(hits.begin(), hits.end(), s.file) == hits.end())
    s.file = hits[0];
  int left = w / 3, h = r.y + r.h - y;
  f.text({x, y, left, 32}, to_string(hits.size()) + " files", 14, dim, true);
  f.text({x + left + 13, y, w - left - 14, 32}, s.file, 14, blue);
  f.inspect({x + left + 13, y, w - left - 14, 32}, "File", s.file);
  y += 40;
  h -= 40;
  int n = h / 35, first = f.scroll({x, y, left, h}, "files", hits.size(), n);
  for (int i = first; i < std::min(int(hits.size()), first + n); ++i)
  {
    auto& file = hits[i];
    f.btn(
        {x, y + (i - first) * 35, left - 12, 32}, std::filesystem::path(file).filename().string(),
        [file](State& v)
        {
          v.file = file;
          v.first["xml"] = 0;
        },
        s.file == file, file);
  }
  Rows lines;
  int k = 0;
  for (auto& l : read(s.file))
  {
    ++k;
    if (query.empty() || fold(s.file).find(query) != string::npos || fold(l).find(query) != string::npos)
      lines.emplace_back(to_string(k), l);
  }
  f.rows({x + left + 13, y, w - left - 13, h}, "xml", lines, 57);
}
} // namespace explorer
