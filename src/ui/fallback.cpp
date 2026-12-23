// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "matching.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
namespace explorer
{
Request matchRequest(Frame& f)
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
string identity(const Font& a)
{
  return a.title() + "   /   " + a.id();
}
namespace
{
void controls(Frame& f, Rect r)
{
  int x = r.x, y = r.y, w = r.w;
  auto& s = f.s;
  bool advanced = s.on("matchOptions");
  int right = x + w;
  int familyWidth = w - (advanced ? 700 : 545);
  f.field({x, y, familyWidth, 35}, "family", "Family / alias");
  f.btn(
      {x + familyWidth + 7, y, 36, 35}, "⌄",
      [](State& v)
      {
        v.choice = "family";
        v["choice"].clear();
        v.first["choice"] = 0;
      },
      false, "Choose installed family");
  x += familyWidth + 52;
  f.toggle({x, y, 106, 35}, "Charset", "charset");
  x += 113;
  auto detail = string(s.on("trim") ? "Trim on" : "Trim off") + "    Wt " + s["weight"] + "   Wd " +
                s["width"] + "   Sl " + s["slant"];
  if (advanced)
  {
    for (auto k : {"weight", "width", "slant"})
    {
      f.text({x, y, 49, 35}, k, 13, dim);
      f.field({x + 48, y, 59, 35}, k, k);
      x += 110;
    }
    f.toggle({x, y, 88, 35}, "Trim", "trim");
  }
  else
    f.text({x, y, right - x - 125, 35}, detail, 13, dim);
  f.toggle({right - 113, y, 113, 35}, "Advanced", "matchOptions");
  f.conditions += "Weight " + s["weight"] + "   Width " + s["width"] + "   Slant " + s["slant"] + "\n";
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
} // namespace
void Workspace::fallback(Frame& f, Rect r)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  profile::Scope timer(profile::stats.fallback);
  controls(f, r);
  y += 44;
  f.tabs({x, y, w, 39}, {"Candidates", "Pipeline", "Coverage", "Languages"});
  f.btn({x + w - 195, y, 195, 32}, "Compare configs  →",
        [](State& v)
        {
          v.go(Configuration, 2);
          v.toggles.insert("configCompare");
        });
  y += 50;
  int h = r.y + r.h - y;
  int t = s.tab[Fallback];
  auto req = matchRequest(f);
  f.conditions += "Matching: " + (s.configPath.empty() ? string("System") : s.configPath) + "   Charset " +
                  (req.charset ? "on" : "off") + "   Trim " + (req.trim ? "on" : "off") + "\n";
  if (t == 3)
  {
    int right = x + w;
    f.field({x, y, w - 380, 35}, "compare", "Language tags separated by commas");
    f.btn({right - 372, y, 156, 35}, "Choose languages",
          [](State& v)
          {
            v.choice = "languages";
            v["languageDraft"] = v["compare"];
            v["choice"].clear();
            v.reset("choice");
            v.first["selectedTags"] = 0;
          });
    f.btn({right - 208, y, 98, 35}, "Reset list",
          [](State& v)
          {
            v["compare"] = defaultLanguages;
            v.reset("compare");
          });
    f.presetButton({right - 102, y, 102, 35});
    compare(f, {x, y + 43, w, h - 43}, std::move(req), false);
    return;
  }
  auto key = matchKeyFor(s.configPath, req);
  if (key != matchKey)
  {
    matched = match(current(s), req);
    matchKey = std::move(key);
    candidate = {};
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
    auto missing = m.missingCount(points);
    f.text({x, y, w, 30},
           "First FC hit    /    " + to_string(m.sorted.size()) + " candidates    •    " +
               to_string(points.size() - missing) + " of " + to_string(points.size()) +
               " code points covered    •    " + to_string(missing) + " missing    /    FcFontSort + charset",
           14, missing ? warning : dim);
    y += 35;
    h -= 138;
    int n = h / 34, start = f.scroll({x, y, w, h}, "runs", points.size(), n);
    for (int i = start; i < std::min(int(points.size()), start + n); ++i)
    {
      int cp = points[i].cp, rank = m.firstFcHit(cp), a = y + (i - start) * 34;
      auto color = tint(rank);
      f.box({x, a + 4, 3, 24}, color);
      f.text({x + 11, a, 88, 32}, token(cp), 15, fg);
      f.text({x + 103, a, 88, 32}, code(cp), 13, dim);
      f.text({x + 196, a, 112, 32}, script(cp), 13, dim);
      f.text({x + 310, a, 100, 32}, rank < 0 ? "Missing" : "#" + to_string(rank + 1), 13, color, true);
      if (rank >= 0)
      {
        auto& font = m.sorted[rank];
        f.text({x + 413, a, w - 432, 32},
               font.title() + "    #" + to_string(font.index) + "    /    " + font.file, 14, color);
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
  auto raw = candidate.preview.lock();
  auto file = fileIdentity(a);
  if (!raw || raw->w != w || candidate.rank != s.candidate || candidate.file != file ||
      candidate.text != req.text)
  {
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
    raw = std::make_shared<const Image>(render(ft, result, w, 73, {}));
    candidate = {s.candidate, ft.pixels(), std::move(file), std::move(req.text), std::move(rows), raw};
  }
  f.image({x, y + 48, w, 73}, raw);
  f.text({x, y + 123, w, 25}, "Candidate only   /   HarfBuzz  •  " + to_string(candidate.pixels) + " px", 13,
         dim);
  f.rows({x, y + 156, w, h - 156}, "candidate", candidate.rows, 105);
  if (raw->retryable())
    candidate = {};
}
void Workspace::config(Frame& f, Rect r)
{
  int x = r.x, y = r.y, w = r.w;
  auto& s = f.s;
  f.tabs({x, y, w, 38}, {"Environment", "Rule files", "Custom configuration"});
  y += 48;
  bool systemActive = s.configPath.empty();
  auto activate = [](State& v, const string& path)
  {
    v.configPath = path;
    v.file.clear();
    v.first["files"] = v.first["xml"] = v.first["environment"] = 0;
  };
  auto open = [](State& v) { v.go(Fallback, v.tab[Fallback]); };
  if (s.tab[Configuration] == 2)
  {
    f.conditions += "Active configuration   " + (systemActive ? string("System") : customPath) + "\n";
    bool comparing = custom && s.on("configCompare");
    if (comparing)
    {
      f.btn({x, y, 165, 32}, "‹  Configuration", [](State& v) { v.toggles.erase("configCompare"); });
      Rect title{x + 179, y, w - 340, 32};
      f.text(title, "System vs Custom    /    " + customPath, 14, accent, true);
      f.inspect(title, "Loaded configuration", customPath);
      f.btn({x + w - 150, y, 150, 32}, "Open fallback  →", open);
      y += 41;
      controls(f, {x, y, w, 35});
      y += 44;
      f.conditions += "System vs Custom   " + customPath + "\nCharset   " + (s.on("charset") ? "on" : "off") +
                      "   Trim   " + (s.on("trim") ? "on" : "off") + "\n";
      compare(f, {x, y, w, r.y + r.h - y}, matchRequest(f), true);
      return;
    }
    f.text({x, y, w, 30}, "Isolated fonts.conf", 17, fg, true);
    y += 36;
    bool reload = custom && customPath == s["config"];
    f.field({x, y, w - 166, 36}, "config", "Path to a complete fonts.conf");
    f.btn({x + w - 157, y, 157, 36}, reload ? "Reload & use" : "Load & use",
          [](State& v)
          {
            if (v["config"].empty())
              throw std::invalid_argument("Enter a configuration path");
            v.loadPath = v["config"];
            ++v.reload;
          });
    y += 46;
    if (!configError.empty())
    {
      Rect err{x, y, w, 32};
      auto reason = "Load failed    /    " + configError;
      f.text(err, reason, 14, warning, true);
      f.inspect(err, "Load failed", reason);
      y += 37;
    }
    f.box({x, y, w, 96}, panel, radius);
    f.text({x + 14, y + 6, 145, 35}, "Custom XML", 14, dim);
    Rect path{x + 160, y + 6, w - 292, 35};
    f.text(path, custom ? "Loaded    /    " + customPath : "Not loaded", 14, custom ? blue : dim, true);
    if (custom)
    {
      f.inspect(path, "Loaded configuration", std::filesystem::absolute(customPath).string());
      f.btn({x + w - 115, y + 8, 101, 31}, "Unload",
            [](State& v)
            {
              v.loadPath = "";
              ++v.reload;
            });
    }
    f.text({x + 14, y + 48, 145, 36}, "Use for analysis", 14, dim);
    f.btn(
        {x + 160, y + 49, 108, 33}, systemActive ? "✓  System" : "System",
        [activate](State& v) { activate(v, {}); }, systemActive);
    if (custom)
    {
      f.btn(
          {x + 275, y + 49, 108, 33}, systemActive ? "Custom" : "✓  Custom",
          [activate, path = customPath](State& v) { activate(v, path); }, !systemActive);
      f.btn(
          {x + w - 365, y + 49, 192, 33}, "Compare with System",
          [](State& v) { v.toggles.insert("configCompare"); }, true);
    }
    f.btn({x + w - 165, y + 49, 151, 33}, "Open fallback  →", open);
    y += 106;
    f.text({x, y, w, 27},
           "Applies to Fallback, Environment and Rule files. Fonts and DALi labels keep the system setup.", 14,
           dim);
    f.text(
        {x, y + 27, w, 27},
        "Shaping Auto follows the selected face. A custom XML supplies its own font directories and includes.",
        14, dim);
    y += 60;
    if (custom)
    {
      f.text({x, y, w, 26},
             "F5 refreshes System. Reload the XML to update Custom. Verify includes in Rule files.", 13, dim);
      y += 29;
      if (configWarning)
      {
        f.text({x, y, w, 27},
               "Warning • Include check incomplete. Check required files and Fontconfig diagnostics.", 14,
               warning, true);
        y += 29;
      }
      f.text({x, y, w, 32}, "Loaded configuration    /    Custom", 15, blue, true);
      f.rows({x, y + 37, w, r.y + r.h - y - 37}, "custom", environment(custom.get()), 185);
    }
    else
    {
      f.text({x, y, w, 31}, "Load an XML file to compare the same request with System.", 15, fg, true);
      f.text({x, y + 34, w, 28},
             "The file is read only. Relative paths start in the application’s working directory.", 14, dim);
    }
    return;
  }
  Rect source{x, y, w - 455, 34};
  string name = systemActive ? "System" : "Custom    /    " + customPath;
  f.text(source, "Showing    /    " + name, 15, accent, true);
  f.inspect(source, "Configuration", name);
  f.conditions += "Configuration   " + name + "\n";
  if (custom)
  {
    f.btn({x + w - 443, y, 130, 34}, "Use system", [activate](State& v) { activate(v, {}); }, systemActive);
    f.btn(
        {x + w - 305, y, 135, 34}, "Use custom", [activate, path = customPath](State& v) { activate(v, path); },
        !systemActive);
  }
  f.btn({x + w - 162, y, 162, 34}, "Open fallback  →", open);
  y += 47;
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
  auto [sourceFiles, inserted] = files.try_emplace(s.configPath);
  if (inserted)
    sourceFiles->second = configFiles(cfg);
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
  for (const auto& file : sourceFiles->second)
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
