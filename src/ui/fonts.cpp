// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "workspace.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <unicode/uchar.h>
#include <utility>
namespace explorer
{
namespace
{
int device(int logical, int zoom)
{
  return std::max(1, int(std::lround(logical * (zoom / 100.f))));
}
} // namespace
// Only an explicit character handoff changes the selected face. Verify Fontconfig hits
// against the actual file before presenting one as a Unicode mapping.
void Workspace::support(State& s, const Font& chosen)
{
  const int cp = std::exchange(s.supporting, -1);
  s.supportError.clear();
  bool advertised = false;
  auto supports = [&](const Font& font)
  {
    if (!font.supports(cp))
      return false;
    advertised = true;
    try
    {
      Face probe(font, 32);
      return !FT_Select_Charmap(probe.get(), FT_ENCODING_UNICODE) && FT_Get_Char_Index(probe.get(), cp) != 0;
    }
    catch (const std::runtime_error&)
    {
      return false;
    }
  };
  if (supports(chosen))
    return;
  for (const auto& font : catalog.fonts)
  {
    profile::checkpoint();
    if (supports(font))
    {
      s.chooseFont(font.id());
      return;
    }
  }
  s.supportError = advertised ? "Fontconfig hits have no readable cmap entry for " + code(cp)
                              : "No installed face supports " + code(cp);
}
void Workspace::fonts(Frame& f, Rect r, const Font& font)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  string filters;
  for (auto [key, title] : Rows{{"weightFilter", "FC "}, {"format", ""}, {"langFilter", "Lang "}})
    if (!s[key].empty())
      filters += (filters.empty() ? "" : " · ") + title + s[key];
  f.field({x, y, w - 610, 35}, "search", "Search family, style or file");
  f.btn(
      {x + w - 602, y, 181, 35}, filters.empty() ? "Advanced filters" : filters,
      [](State& v)
      {
        if (!v.toggles.erase("advancedFilters"))
          v.toggles.insert("advancedFilters");
      },
      s.on("advancedFilters") || !filters.empty(), "Advanced filters  " + filters);
  f.field({x + w - 413, y, 108, 35}, "contains", "U+ or char");
  f.toggle({x + w - 298, y, 73, 35}, "Mono", "mono");
  f.toggle({x + w - 218, y, 73, 35}, "Color", "color");
  f.toggle({x + w - 138, y, 88, 35}, "Variable", "variable");
  f.btn(
      {x + w - 43, y, 43, 35}, "×",
      [](State& v)
      {
        for (auto k : {"mono", "color", "variable"})
          v.toggles.erase(k);
        for (auto k : {"search", "format", "langFilter", "contains", "weightFilter"})
          v[k] = "";
        v.reset("search");
      },
      false, "Clear filters");

  f.conditions += "Filters   " + filters + (s.on("mono") ? " Mono" : "") + (s.on("color") ? " Color" : "") +
                  (s.on("variable") ? " Variable" : "") + "\n";
  if (s.on("advancedFilters"))
  {
    y += 43;
    r.h -= 43;
    f.field({x, y, 143, 35}, "weightFilter", "FC weight");
    f.btn({x + 150, y, 105, 35}, "Weight  ⌄",
          [](State& v)
          {
            v.choice = "weightFilter";
            v["choice"].clear();
            v.first["choice"] = 0;
          });
    f.field({x + 263, y, 185, 35}, "format", "Format");
    f.field({x + 456, y, 212, 35}, "langFilter", "Supported language");
    f.btn({x + 676, y, 162, 35}, "Clear advanced",
          [](State& v)
          {
            v["weightFilter"] = v["langFilter"] = v["format"] = "";
            v.reset("search");
          });
  }
  string key = s["search"] + '\0' + s["format"] + '\0' + s["langFilter"] + '\0' + s["contains"] + '\0' +
               s["weightFilter"] + '\0' + to_string(s.on("mono")) + to_string(s.on("variable")) +
               to_string(s.on("color"));
  if (filterKey != key)
  {
    int weight = s["weightFilter"].empty() ? -1 : integer(s["weightFilter"], 0, 1000, "FC weight");
    auto matches = catalog.find({s["search"], s["format"], s["langFilter"], s["contains"], s.on("mono"),
                                 s.on("color"), s.on("variable"), weight});
    families.clear();
    counts.clear();
    matchCount = matches.size();
    for (auto i : matches)
    {
      auto& a = catalog.fonts[i];
      if (families.empty() || a.family != catalog.fonts[families.back()].family)
      {
        families.push_back(i);
        counts.push_back(0);
      }
      ++counts.back();
    }
    matchingFaces = std::move(matches);
    filterKey = key;
  }
  if (!s.supportError.empty())
  {
    f.text({x, y + 60, w, 40}, s.supportError, 16, warning);
    return;
  }
  auto firstStyle = std::lower_bound(catalog.fonts.begin(), catalog.fonts.end(), font.family,
                                     [](const Font& a, const string& b) { return a.family < b; });
  auto lastStyle = std::upper_bound(firstStyle, catalog.fonts.end(), font.family,
                                    [](const string& a, const Font& b) { return a < b.family; });
  int styleCount = lastStyle - firstStyle;
  int left = std::clamp(w / 4, 254, 328);
  y += 51;
  f.box({x, y, left, r.h - 51}, panel, 7);
  f.text({x + 13, y + 5, left - 24, 33},
         to_string(families.size()) + (families.size() == 1 ? " family" : " families") + "   /   " +
             to_string(matchCount) + (matchCount == 1 ? " face" : " faces"),
         13, dim, true);
  Rect list{x, y + 43, left, r.h - 100};
  constexpr int rowHeight = 49;
  int n = list.h / rowHeight, start = f.scroll(list, "fonts", families.size(), n);
  auto stripId = std::make_tuple(filterKey, font.family, start, n);
  auto previous = stripId == stripKey ? familyStrip.lock() : nullptr;
  std::shared_ptr<Image> strip;
  if (!previous)
    strip = std::make_shared<Image>(54, n * rowHeight, panel);
  bool retry = false;
  f.recycle(start, std::min(n, int(families.size()) - start), 2);
  for (int i = start; i < std::min(start + n, int(families.size())); ++i)
  {
    auto& a = catalog.fonts[families[i]];

    profile::checkpoint();
    Rect b{x + 5, list.y + (i - start) * rowHeight, left - 15, rowHeight - 1};
    bool current = a.family == font.family;
    if (current)
    {
      f.box(b, selected, radius);
      f.box({b.x, b.y + 8, 3, b.h - 16}, accent, 1);
    }
    f.text({b.x + 64, b.y, b.w - 95, b.h}, a.family, body, current ? accent : fg, current);
    f.text({b.x + b.w - 31, b.y, 30, b.h}, to_string(counts[i]), small, dim, false, true);
    // Render the first matching face directly. Pick a covered letter for non-Latin fonts.
    auto bg = current ? selected : panel;
    auto id = a.id();
    auto sample = samples.get({id, 0, 54, b.h, bg},
                              [&]
                              {
                                try
                                {
                                  Face example(a, 22);
                                  string sampleText = "Aa";
                                  if (a.color && FT_Get_Char_Index(example.get(), 0x1f44d))
                                    sampleText = "👍";
                                  else if (!a.supports('A') || !a.supports('a'))
                                  {
                                    auto ft = example.get();
                                    FT_UInt gid;
                                    auto cp = FT_Get_First_Char(ft, &gid);
                                    while (gid && cp <= 0x10ffff && (!u_isgraph(cp) || u_isUWhiteSpace(cp)))
                                      cp = FT_Get_Next_Char(ft, cp, &gid);
                                    if (!gid || cp > 0x10ffff)
                                      return Image(54, b.h, bg);
                                    sampleText = utf8(cp);
                                  }
                                  return render(example, example.shape(sampleText, {}), 54, b.h, {bg, fg}, 22);
                                }
                                catch (const std::exception&)
                                {
                                  return Image(54, b.h, bg);
                                }
                              });
    if (sample->status != RasterStatus::Ready)
    {
      f.window = {};
      f.text({x + 11, b.y, 54, b.h}, "!", 14, warning, true, true);
    }
    retry |= sample->retryable();
    if (strip)
      std::copy(sample->data.begin(), sample->data.end(),
                strip->data.begin() + (i - start) * rowHeight * strip->w);
    f.hit(
        b,
        [id = std::move(id)](State& v)
        {
          v.chooseFont(id);
          if (!v["contains"].empty())
          {
            v.cp = parseCode(v["contains"]);
            v["glyph"] = v["contains"];
            v["glyphBlock"].clear();
            v.toggles.erase("byId");
            v.reset("glyph");
          }
        },
        a.title());
  }
  if (strip)
  {
    previous = strip;
    stripKey = std::move(stripId);
    if (!retry)
      familyStrip = strip;
    else
      familyStrip.reset();
  }
  f.images.push_back({{x + 11, list.y, previous->w, previous->h}, previous});
  x += left + 20;
  w -= left + 20;
  const bool filteredList = matchCount != catalog.fonts.size();
  auto matchesStyle = [&](auto it)
  { return std::binary_search(matchingFaces.begin(), matchingFaces.end(), int(it - catalog.fonts.begin())); };
  auto currentStyle = std::find_if(firstStyle, lastStyle, [&](const Font& a) { return a.sameFace(font); });
  const bool outside = filteredList && (currentStyle == lastStyle || !matchesStyle(currentStyle));
  int fixed = filteredList ? 350 : 184;
  f.text({x, y, w - fixed, 36}, font.family, familyTitle, fg);
  if (filteredList)
    f.text({x + w - fixed, y, 180, 36}, outside ? "Selection outside filter" : "✓ Matching styles", 13,
           outside ? warning : dim);
  f.text({x + w - 184, y, 184, 36}, font.format + "   /   #" + to_string(font.index), 13, dim, false, true);
  f.inspect({x, y, w - 184, 36}, "Font", font.id());
  y += 42;
  int per = std::max(1, (w - 82) / 125);
  int offset = std::clamp(s.first["styles"], 0, std::max(0, styleCount - per));
  if (offset > 0)
    f.btn({x, y, 32, 30}, "‹", [](State& v) { v.first["styles"] = std::max(0, v.first["styles"] - 1); });
  if (offset + per < styleCount)
    f.btn({x + w - 32, y, 32, 30}, "›", [max = std::max(0, styleCount - per)](State& v)
          { v.first["styles"] = std::min(max, v.first["styles"] + 1); });
  for (int i = offset; i < std::min(styleCount, offset + per); ++i)
  {
    auto& a = firstStyle[i];
    int cw = (w - 78) / per;
    Rect styleRect{x + (styleCount > per ? 40 : 0) + (i - offset) * cw, y, cw - 5, 30};

    bool current = a.sameFace(font);
    string title = a.style.empty() ? (a.slant ? "Var. italic" : "Variable") : a.style;
    if (filteredList && matchesStyle(firstStyle + i))
      title = "✓ " + title;
    f.btn(
        styleRect, title,
        [id = a.id(), offset](State& v)
        {
          v.chooseFont(id);
          v.first["styles"] = offset;
        },
        current, a.id());
    if (current)
      f.box({styleRect.x + 10, y + 27, styleRect.w - 20, 2}, accent);
  }
  y += 36;
  f.tabs({x, y, w, 40}, {"Preview", "Glyphs", "Details", "Sequences"});
  if (s.tab[Fonts] == DetailsTab)
    f.toggle({x + w - 225, y, 225, 31}, "File faces & instances", "fileFaces");
  y += 53;
  int h = r.y + r.h - y;
  int tab = s.tab[Fonts];
  if (tab == DetailsTab && s.on("fileFaces"))
  {
    std::vector<const Font*> linked;
    for (auto& a : catalog.fonts)
      if (a.file == font.file)
        linked.push_back(&a);
    f.text({x, y, w, 34}, "File faces and instances   /   " + font.file, 14, blue);
    f.inspect({x, y, w, 34}, "File", font.file);
    int n = (h - 41) / 38, start = f.scroll({x, y + 41, w, h - 41}, "collection", linked.size(), n);
    for (int i = start; i < std::min(int(linked.size()), start + n); ++i)
    {
      auto& a = *linked[i];
      f.btn(
          {x, y + 41 + (i - start) * 38, w - 12, 34}, "#" + to_string(a.index) + "    " + a.title(),
          [id = a.id()](State& v) { v.chooseFont(id); }, a.sameFace(font));
    }
    return;
  }
  if (tab == PreviewTab)
  {
    f.toggle({x, y, 94, 32}, "Baseline", "baseline");
    f.toggle({x + 101, y, 104, 32}, "Asc / desc", "metrics");
    f.text({x + 216, y, 30, 32}, "FG", 12, dim);
    f.field({x + 244, y, 88, 32}, "fg", "RGB");
    f.text({x + 342, y, 29, 32}, "BG", 12, dim);
    f.field({x + 369, y, 88, 32}, "bg", "RGB");
    f.btn({x + w - 112, y, 112, 32}, "Shape  →",
          [](State& v)
          {
            v["path"] = v["index"] = v["pinAxes"] = "";
            v.go(Shaping);
          });
    y += 43;
    h -= 43;
  }
  if (tab == PreviewTab && !s["axes"].empty())
    f.field({x, y, 175, 32}, "axes", "wght=500");
  if (!s["axes"].empty())
    f.conditions += "Axes   " + s["axes"] + "\n";
  auto& face = this->face(font, f.size(), s["axes"]);
  if (tab == DetailsTab)
  {
    if (info.empty())
      info = face.details(font);
    // Jump links leave the entire metadata table scrollable and copyable.
    int left = x;
    for (auto [label, key] : Rows{{"Overview", "Family"},
                                  {"Metrics", "Units per em"},
                                  {"Table list", "FC languages"},
                                  {"Axes", "Axes"}})
    {
      auto it = std::find_if(info.begin(), info.end(), [&](auto& row) { return row.first == key; });
      if (it == info.end())
        continue;
      int offset = it - info.begin() + (key == "FC languages");
      f.btn({left, y, 103, 30}, label, [offset](State& v) { v.first["info"] = offset; });
      left += 111;
    }
    f.rows({x, y + 40, w, h - 40}, "info", info, 130);
    return;
  }
  if (tab == SequencesTab)
  {
    sequences(f, {x, y, w, h}, font, face);
    return;
  }
  if (tab == GlyphsTab)
  {
    if (cells.empty())
      cells = face.cmap();
    glyphs(f, {x, y, w, h}, font, face);
    return;
  }
  if (!face.axisInfo.empty())
  {
    if (s["axes"].empty())
      f.field({x, y, 175, 32}, "axes", "wght=500");
    f.text({x + 186, y, w - 186, 32}, face.axisInfo, 13, dim);
    f.inspect({x + 186, y, w - 186, 32}, "Range", face.axisInfo);
    y += 42;
    h -= 42;
  }
  auto p = f.paint();
  int ph = std::clamp((h - 124) / 2, 52, 150);
  int target = device(f.size(), s.zoom), pw = device(w, s.zoom), height = device(ph, s.zoom);
  auto previewKey = std::make_tuple(pw, height, s.zoom, p.bg, p.fg, p.baseline, p.metrics);
  auto raw = preview.image.lock();
  if (!raw || raw->retryable() || preview.key != previewKey || preview.text != s["text"] ||
      preview.language != s["lang"])
  {
    Params params;
    params.language = s["lang"];
    params.pixels = f.size();
    auto result = face.preview(s["text"], params);
    // Preserve the logical HB result and analysis face. Only the presentation raster changes.
    std::optional<Face> output;
    if (target != f.size() && FT_IS_SCALABLE(face.get()))
      output.emplace(font, target, s["axes"]);
    const Face& display = output ? *output : face;
    double ratio = double(display.pixels()) / face.pixels();
    double scale = previewScale(display, height, target);
    int inset = device(12, s.zoom);
    auto metrics = display.get()->size->metrics;
    bool clipped =
        result.x * ratio * scale > 64LL * (pw - 2 * inset) ||
        (result.lineBreaks.size() + 1) * std::round((metrics.ascender - metrics.descender) * scale / 64.) >
            height;
    raw = std::make_shared<const Image>(render(display, result, pw, height, p, target, ratio, inset));
    preview = {raw, previewKey, s["text"], params.language, result.glyphs.size(), result.missing, clipped};
  }
  f.text({x, y, w - 233, 31},
         string("RAW   /   FreeType + HarfBuzz") + (raw->colr ? " + COLRv1" : "") +
             (preview.clipped ? "    •    clipped" : ""),
         13, accent, true);
  f.inspect({x, y, w - 233, 31}, "Input sequence",
            sequence(s["text"]) + "\nCoverage and visible output alone do not prove sequence support. Check "
                                  "Shaping for individual glyphs.");
  f.text({x + w - 232, y, 232, 31},
         to_string(face.pixels()) + (face.pixels() == f.size() ? " px    " : " px strike    ") +
             to_string(preview.glyphs) + " glyphs    " + to_string(preview.missing) + " missing",
         13, preview.missing ? warning : dim);
  y += 33;
  if (raw->status != RasterStatus::Ready)
    f.text({x + 5, y, w - 10, 21}, raw->issue(), 13, warning, true);
  f.images.emplace_back(Rect{x, y, w, ph}, std::move(raw));
  y += ph + 12;
  f.text({x, y, w, 31}, "DALi   /   Label     •     System fallback, resolved face unavailable", 13, blue,
         true);
  y += 33;
  f.preview({x, y, w, ph}, font.family, font.weight, font.width, font.slant, p);
  y += ph + 11;
  f.text({x, y, w, 25},
         font.style + "    /    " + to_string(face.get()->num_glyphs) + " glyphs    /    " +
             (FT_IS_SCALABLE(face.get()) ? "Scalable" : "Bitmap"),
         13, dim);
  y += 27;
  if (y + 24 <= r.y + r.h)
  {
    f.text({x, y, w, 24}, font.file, 13, faint);
    f.inspect({x, y, w, 24}, "Path", font.file);
  }
}
void Workspace::glyphs(Frame& f, Rect r, const Font&, Face& face)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  f.field({x, y, w - 432, 32}, "glyph", "U+ / name / ID");
  f.field({x + w - 425, y, 134, 32}, "glyphBlock", "Block");
  f.toggle({x + w - 284, y, 102, 32}, "Glyph ID", "byId");
  f.toggle({x + w - 175, y, 78, 32}, "Grid", "grid");
  f.toggle({x + w - 90, y, 90, 32}, "Outline", "outline");
  bool byId = s.on("byId");
  f.conditions += byId ? "Glyph ID mode\n" : "Character mode\n";
  auto q = fold(s["glyph"]), b = fold(s["glyphBlock"]);
  const bool all = !byId && q.empty() && b.empty();
  const auto& matches = all ? cells : filtered;
  auto key = (byId ? "id" : "cp") + s["glyph"] + '\0' + b;
  if (key != searchKey)
  {
    searchKey.clear();
    filtered.clear();
    if (byId)
    {
      auto count = face.get()->num_glyphs;
      if (q.empty())
      {
        filtered.reserve(count);
        for (unsigned i = 0; i < count; ++i)
          filtered.push_back({-1, i});
      }
      else
      {
        validateUtf8(s["glyph"]);
        unsigned id;
        auto result = std::from_chars(q.data(), q.data() + q.size(), id);
        if (result.ec == std::errc() && id < count && q == to_string(id))
          filtered.push_back({-1, id});
      }
    }
    else if (!all)
    {
      int cp = parseCode(s["glyph"]);
      for (size_t i = 0; i < cells.size(); ++i)
      {
        if (!(i % 1024))
          profile::checkpoint();
        auto c = cells[i];
        if ((q.empty() || c.cp == cp || (cp < 0 && matchesName(c.cp, q))) &&
            (b.empty() || fold(block(c.cp)).find(b) != string::npos))
          filtered.push_back(c);
      }
    }
    searchKey = key;
    if ((!q.empty() || !b.empty()) ||
        std::none_of(matches.begin(), matches.end(), [&](auto c) { return int(c.gid) == s.gid; }))
      s.gid = -1;
  }
  y += 42;
  int grid = w * 55 / 100;
  f.text({x, y, grid, 25},
         to_string(matches.size()) +
             (byId ? (matches.size() == 1 ? " glyph" : " glyphs")
                   : (matches.size() == 1 ? " character" : " characters")) +
             "   /   " + to_string(cells.size()) + " mapped",
         13, dim);
  if (s.gid < 0 && !matches.empty())
  {
    auto initial = matches.size() > 1 && matches.front().cp == 32 ? matches[1] : matches.front();
    s.gid = initial.gid;
    s.glyphCp = initial.cp;
  }
  int h = r.y + r.h - y;
  auto inspectBitmap = [&](Rect area)
  {
    int width = device(area.w, s.zoom), height = device(area.h, s.zoom);
    auto p = f.paint();
    auto key = std::make_tuple(s.gid, width, height, p.bg, p.fg, p.grid, p.outline);
    if (!inspection || inspection->retryable() || key != inspectionKey)
    {
      inspection = std::make_shared<const Image>(glyphImage(face, s.gid, width, height, p, true));
      inspectionKey = key;
    }
    f.images.emplace_back(area, inspection);
    string issue = inspection->issue();
    if (!s.gid)
      issue = "Missing glyph (.notdef)";
    else if (inspection->status == RasterStatus::Empty && byId &&
             std::any_of(cells.begin(), cells.end(),
                         [&](auto& c) { return c.gid == unsigned(s.gid) && u_isUWhiteSpace(c.cp); }))
      issue = "Whitespace glyph";
    else if (inspection->status == RasterStatus::Empty && s.glyphCp >= 0 && u_isUWhiteSpace(s.glyphCp))
      issue = "Whitespace glyph";
    if (!issue.empty())
      f.text({area.x, area.y, area.w, 23}, issue, 13, warning, true, true);
  };
  if (s.on("enlarge") && !matches.empty() && s.gid >= 0)
  {
    f.btn({x + w - 133, y, 133, 29}, "Back to grid", [](State& v) { v.toggles.erase("enlarge"); });
    Rect image{x, y + 39, w, h - 72};
    inspectBitmap(image);
    f.hit(image, [](State& v) { v.toggles.erase("enlarge"); }, "Back to grid");
    const auto& g = *inspection->inspection;
    f.text({x, y + h - 26, w, 24},
           "GID " + to_string(s.gid) + "    Advance " + number(g.advance, 4) + " px    Bearing (" +
               number(g.bearingX, 4) + ", " + number(g.bearingY, 4) + ") px    •    Origin / baseline / box",
           13, dim);
    return;
  }
  auto [cols, cw, start, n, begin, end] = f.grid({x, y + 31, grid, h - 31}, "glyphs", matches.size(), 72, 76);
  if (!matches.empty())
  {
    Image pixels(grid - 5, n * 76, base);
    f.recycle(begin, end - begin, 1);
    for (int i = begin; i < end; ++i)
    {
      profile::checkpoint();
      auto c = matches[i];
      int left = i % cols * cw, top = (i / cols - start) * 76;
      Rect a{x + left, y + 31 + top, cw - 5, 71};
      bool current = int(c.gid) == s.gid && (byId || s.glyphCp == c.cp);
      auto bg = current ? selected : panel;
      auto tile =
          gridTiles.get({"", c.gid, a.w, 47, bg}, [&] { return glyphImage(face, c.gid, a.w, 47, {bg, fg}); });
      for (int row = 0; row < a.h; ++row)
      {
        auto dest = pixels.data.begin() + (top + row) * pixels.w + left;
        if (row < 47)
          std::copy_n(tile->data.begin() + row * tile->w, tile->w, dest);
        else
          std::fill_n(dest, a.w, opaque(bg));
      }
      if (tile->status != RasterStatus::Ready)
      {
        f.window = {};
        string label = tile->status == RasterStatus::UnsupportedPaint  ? "COLRv1!"
                       : tile->status == RasterStatus::MissingSvgHooks ? "SVG!"
                       : tile->status == RasterStatus::Unsupported     ? "Format!"
                       : tile->status == RasterStatus::OutOfMemory     ? "Memory!"
                       : tile->status == RasterStatus::Failed          ? "Error"
                       : c.cp >= 0 && u_isUWhiteSpace(c.cp)            ? "Space"
                                                                       : "Empty";
        f.text({a.x, a.y, a.w, 46}, label, 11, dim, false, true);
      }
      if (current)
        pixels.bands.push_back({float(left), float(top + 69), float(a.w), 2, accent});
      f.text({a.x, a.y + 46, a.w, 22}, byId ? "#" + to_string(c.gid) : code(c.cp), 11, current ? accent : dim,
             current, true);
      f.hit(
          a,
          [c](State& v)
          {
            v.gid = c.gid;
            v.glyphCp = c.cp;
            v.first["glyphInfo"] = 0;
          },
          byId ? "Glyph " + to_string(c.gid) : name(c.cp));
    }
    f.image({x, y + 31, pixels.w, pixels.h}, std::move(pixels));
  }
  if (matches.empty())
  {
    f.text({x, y + 44, w, 32}, "No glyphs match this query", 14, dim);
    return;
  }
  if (s.gid < 0)
    return;
  x += grid + 12;
  w -= grid + 12;
  int ph = std::clamp(h / 3, 70, 215);
  inspectBitmap({x, y, w, ph});
  auto guides = inspection->colr                       ? "COLRv1  •  origin  •  advance  •  paint box"
                : inspection->inspection->path.empty() ? "Origin  •  advance  •  base box"
                                                       : "Origin  •  advance  •  base box  •  outline";
  f.text({x, y + ph, w, 24}, guides, 12, dim, false, true);
  f.hit(
      {x, y, w, ph + 24}, [](State& v) { v.toggles.insert("enlarge"); },
      "Click to enlarge the glyph and its metric guides");
  if (s.gid != selectedGid)
  {
    s.first["glyphInfo"] = 0;
    string mapping;
    int first = -1;
    for (auto c : cells)
      if (int(c.gid) == s.gid)
      {
        if (first < 0)
          first = c.cp;
        mapping += code(c.cp) + " ";
      }
    auto rows = face.glyphDetails(s.gid, inspection.get());
    rows.emplace_back("Mappings", mapping.empty() ? "Unmapped" : mapping);
    mappedPoint = first;
    selectedGid = s.gid;
    glyphInfo = std::move(rows);
  }
  auto first = byId ? mappedPoint : s.glyphCp;
  if (first >= 0)
    f.btn({x, y + ph + 25, w, 28}, code(first) + "   →   Unicode",
          [first](State& v)
          {
            v.cp = first;
            v["char"] = code(first);
            v["block"] = v["category"] = v["scriptFilter"] = "";
            v.toggles.erase("emojiOnly");
            v.first["properties"] = 0;
            v.go(Unicode, 1);
          });
  f.rows({x, y + ph + 57, w, h - ph - 57}, "glyphInfo", glyphInfo, 107);
}
} // namespace explorer
