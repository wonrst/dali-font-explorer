// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "workspace.h"
#include FT_TRUETYPE_TABLES_H
#include <algorithm>
#include <stdexcept>
#include <unicode/uchar.h>
namespace explorer
{
namespace
{
void setCharacter(State& s, int cp)
{
  s.cp = cp;
  s["char"] = code(cp);
  s["block"] = s["category"] = s["scriptFilter"] = "";
  s.toggles.erase("emojiOnly");
  s.first["properties"] = 0;
  s.go(Unicode, 1);
}
void append(State& v, const string& t)
{
  v["text"] += t;
  v.point = std::max(0, int(decode(v["text"]).size()) - 1);
  v.first["build"] = v.point;
}
void browser(Workspace& ws, Frame& f, Rect r)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  f.field({x, y, w - 640, 35}, "char", "Character, U+1F600, 0x41 or name");
  f.field({x + w - 547, y, 151, 35}, "block", "Block");
  f.field({x + w - 387, y, 126, 35}, "scriptFilter", "Script");
  f.field({x + w - 252, y, 102, 35}, "category", "Category");
  f.toggle({x + w - 632, y, 76, 35}, "All", "allCodes");
  f.toggle({x + w - 141, y, 91, 35}, "Emoji", "emojiOnly");
  f.btn({x + w - 41, y, 41, 35}, "×",
        [](State& v)
        {
          v["char"] = v["block"] = v["scriptFilter"] = v["category"] = "";
          v.toggles.erase("emojiOnly");
          v.toggles.erase("allCodes");
          v.first["characters"] = v.first["characterGrid"] = 0;
        });
  string key = s["char"] + '\0' + s["block"] + '\0' + s["scriptFilter"] + '\0' + s["category"] + '\0' +
               to_string(s.on("emojiOnly")) + to_string(s.on("allCodes"));
  if (ws.unicodeKey != key)
  {
    ws.unicodeResults = characters(s["char"], s["block"], s["scriptFilter"], s["category"], s.on("emojiOnly"),
                                   s.on("allCodes"));
    ws.unicodeKey = key;
  }
  auto& found = ws.unicodeResults;
  if (!found.isEmpty() && !found.contains(s.cp))
    s.cp = found.charAt(0);
  y += 48;
  int left = w * 49 / 100;
  f.text({x, y, left, 31}, to_string(found.size()) + " results    /    Unicode " + unicodeVersion(), 14, dim,
         true);
  f.toggle({x + left - 93, y, 81, 30}, "Grid", "charGrid");
  if (found.isEmpty())
    return;
  int h = r.y + r.h - y, n = (h - 40) / 39;
  if (s.on("charGrid"))
  {
    Rect r{x, y + 40, left - 8, h - 40};
    auto g = f.grid(r, "characterGrid", found.size(), 76, 78);
    f.box({r.x, r.y, r.w - 10, r.h}, panel, radius);
    f.recycle(g.begin, g.end - g.begin, 2);
    for (int i = g.begin; i < g.end; ++i)
    {
      int c = found.charAt(i);
      Rect b{x + i % g.columns * g.stride, r.y + (i / g.columns - g.top) * 78, g.stride - 7, 74};
      if (c == s.cp)
      {
        f.box(b, selected, 4);
        f.box({b.x + 8, b.y + 72, b.w - 16, 2}, accent);
      }
      bool printable = u_isgraph(c) && !U_IS_SURROGATE(c);
      f.text({b.x, b.y + 3, b.w, 46}, printable ? utf8(c) : "·", 26, printable ? fg : faint, false, true);
      f.text({b.x, b.y + 48, b.w, 22}, code(c), 11, c == s.cp ? accent : dim, false, true);
      f.hit(
          b,
          [c](State& v)
          {
            v.cp = c;
            v.first["properties"] = 0;
          },
          name(c));
    }
  }
  else
  {
    int top = f.scroll({x, y + 40, left, h - 40}, "characters", found.size(), n);
    f.recycle(top, std::min(n, found.size() - top), 3);
    for (int i = top; i < std::min(int(found.size()), top + n); ++i)
    {
      auto c = found.charAt(i);
      Rect a{x, y + 40 + (i - top) * 39, left - 12, 37};
      if (c == s.cp)
      {
        f.box(a, selected, 4);
        f.box({x, a.y + 6, 3, 25}, accent, 1);
      }
      f.text({x + 4, a.y, 59, 37}, u_iscntrl(c) || U_IS_SURROGATE(c) ? "·" : token(c), 16, accent, false, true);
      f.text({x + 70, a.y, 88, 37}, code(c), 13, blue);
      f.text({x + 162, a.y, left - 182, 37}, name(c), 13);
      f.hit(
          a,
          [c](State& v)
          {
            v.cp = c;
            v.first["properties"] = 0;
          },
          name(c));
    }
  }
  x += left + 17;
  w -= left + 17;
  int cp = s.cp;
  f.text({x, y, w - 283, 34}, code(cp), 17, fg, true);
  if (!U_IS_SURROGATE(cp))
  {
    f.btn({x + w - 277, y, 170, 34}, "Supporting fonts  →",
          [cp](State& v)
          {
            v["contains"] = v["glyph"] = code(cp);
            v["weightFilter"] = v["search"] = v["format"] = v["langFilter"] = v["glyphBlock"] = "";
            for (auto k : {"byId", "mono", "color", "variable"})
              v.toggles.erase(k);
            v.gid = -1;
            v.first["fonts"] = v.first["glyphs"] = 0;
            v.supporting = cp;
            v.go(Fonts, GlyphsTab);
          });
    f.btn({x + w - 100, y, 100, 34}, "+ Builder",
          [cp](State& v)
          {
            append(v, utf8(cp));
            v.go(Unicode, BuilderTab);
          });
  }
  f.rows({x, y + 44, w, h - 44}, "properties", properties(cp), std::min(181, w / 2));
}
void inspector(Frame& f, Rect r, const Analysis& a)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  auto summary = to_string(s["text"].size()) + " UTF-8 bytes    /    " + to_string(a.units) +
                 " UTF-16 units    /    " + to_string(a.points.size()) + " code points    /    " +
                 to_string(a.clusters.size()) + " graphemes";
  f.text({x, y, w - 166, 34}, summary, w < 1050 ? 14 : 16, accent, true);
  f.inspect({x, y, w - 166, 34}, "Counts", summary);
  f.toggle({x + w - 160, y, 160, 34}, "Show invisibles", "visible");
  y += 49;
  f.box({x, y, w, 85}, panel, 6);
  auto shown = s.on("visible") ? a.visible : s["text"];
  f.text({x + 14, y + 3, w - 28, 46}, shown, 19, fg);
  f.text({x + 14, y + 48, w - 28, 30}, a.sequence, 14, blue);
  f.inspect({x, y, w, 47}, "Display", shown);
  f.inspect({x, y + 47, w, 38}, "Sequence", a.sequence);
  y += 105;
  int h = r.y + r.h - y;
  const int widths[] = {49, 67, 72, 78, 94, w - 674, 117, 64, 70, 53};
  const char* titles[] = {"#",      "Byte", "UTF-16", "Char", "Scalar", "Unicode name",
                          "Script", "Cat.", "Bidi",   "CCC"};
  int n = (h - 37) / 35, start = f.scroll({x, y, w, h}, "points", a.points.size(), n);
  for (int j = -1; j < std::min(n, int(a.points.size()) - start); ++j)
  {
    int i = start + j, pos = y + (j + 1) * 35, xx = x;
    if (j < 0)
      f.box({x, pos, w - 10, 34}, button, 4);
    auto p = j < 0 ? Point{} : a.points[i];
    int c = p.cp;
    string data[] = {
        to_string(i), to_string(p.byte), to_string(p.unit), token(c), code(c),
        name(c),      script(c),         category(c),       bidi(c),  to_string(u_getCombiningClass(c))};
    for (int k = 0; k < 10; ++k)
    {
      f.text({xx + 6, pos, widths[k] - 8, 34}, j < 0 ? titles[k] : data[k], 13,
             j < 0    ? dim
             : k == 4 ? accent
                      : fg,
             j < 0);
      xx += widths[k];
    }
    if (j >= 0)
    {
      f.box({x, pos + 34, w - 10, 1}, line);
      f.hit({x, pos, w - 11, 34}, [c](State& v) { setCharacter(v, c); }, name(c) + "   •   Open character");
    }
  }
}
void builder(Frame& f, Rect r, const std::vector<Point>& points)
{
  int x = r.x, y = r.y, w = r.w;
  f.field({x, y, w - 599, 34}, "codes", "U+1F469 200D 1F4BB");
  f.btn({x + w - 590, y, 81, 34}, "Insert", [](State& v) { append(v, fromCodes(v["codes"])); });
  f.btn({x + w - 501, y, 102, 34}, "Character", [](State& v) { v.go(Unicode, 1); });
  f.field({x + w - 389, y, 55, 34}, "repeat", "N");
  f.btn({x + w - 326, y, 88, 34}, "Repeat",
        [](State& v)
        {
          int n = integer(v["repeat"], 1, 1000, "Repeat");
          auto& text = v["text"];
          if (text.size() * n > 1024 * 1024)
            throw std::length_error("Builder repeat limit is 1 MiB");
          string t = text;
          for (int i = 1; i < n; ++i)
            text += t;
        });
  f.btn({x + w - 229, y, 132, 34}, "Analyze string", [](State& v) { v.go(Unicode); });
  f.btn({x + w - 88, y, 88, 34}, "Clear", [](State& v) { v.replaceText(""); });
  y += 47;
  int i = 0;
  for (auto& [k, v] : Rows{{"VS15", "︎"},
                           {"VS16", "️"},
                           {"ZWJ", "‍"},
                           {"ZWNJ", "‌"},
                           {"ZWSP", "​"},
                           {"SHY", "­"},
                           {"LRM", "‎"},
                           {"RLM", "‏"},
                           {"LF", "\n"},
                           {"TAB", "\t"}})
  {
    int cw = w / 10;
    f.btn({x + cw * i++, y, cw - 6, 29}, "+ " + k, [v](State& s) { append(s, v); });
  }
  y += 48;
  int left = w * 43 / 100;
  f.text({x, y, left - 193, 33}, "Sequence", 15, dim, true);
  for (int delta = -1; delta <= 1; ++delta)
    f.btn(
        {x + left - 188 + (delta + 1) * 60, y, 53, 33},
        delta == 0  ? "×"
        : delta < 0 ? "↑"
                    : "↓",
        [delta](State& s)
        {
          int index = s.point;
          s["text"] = changePoint(s["text"], index, delta);
          int count = decode(s["text"]).size();
          s.point = std::clamp(index + delta, 0, std::max(0, count - 1));
        },
        false, delta ? "Move selected code point" : "Remove selected code point");
  f.text({x + left + 18, y, w - left - 18, 33}, "Export   /   Select a row to copy", 15, blue, true);
  y += 44;
  int h = r.y + r.h - y, n = h / 36, top = f.scroll({x, y, left, h}, "build", points.size(), n);
  for (int j = top; j < std::min(top + n, int(points.size())); ++j)
  {
    int cp = points[j].cp;
    Rect row{x, y + 36 * (j - top), left - 12, 34};
    f.box(row, j == f.s.point ? selected : panel, 4);
    f.text({x + 10, row.y, left - 30, 34},
           to_string(j) + "     " + code(cp) + "     " + token(cp) + "     " + name(cp), 13,
           j == f.s.point ? accent : fg);
    f.hit(row, [j](State& s) { s.point = j; }, name(cp));
  }
  x += left + 18;
  w -= left + 18;
  auto formats = encodings(f.s["text"]);
  int rowHeight = std::min(43, h / 9);
  i = 0;
  for (auto& [k, v] : formats)
  {
    Rect row{x, y + i++ * rowHeight, w, rowHeight - 2};
    f.box(row, panel, 4);
    f.text({x + 10, row.y, 108, row.h}, k, 13, accent, true);
    f.text({x + 125, row.y, w - 135, row.h}, v, 13);
    f.hit(row, [v](State& s) { s.copy = v; }, v);
  }
}
} // namespace

int EmojiThumbnails::shape(const string& text) const
{
  auto points = decode(text);
  if (text.find("\uFE0E") != string::npos ||
      (points.size() == 1 && !u_hasBinaryProperty(points.front().cp, UCHAR_EMOJI_PRESENTATION)))
    return label;
  auto result = face->shape(text, {});
  return !result.missing && result.glyphs.size() == 1 ? int(result.glyphs.front().id) : label;
}

std::shared_ptr<const Image> EmojiThumbnails::tile(unsigned gid)
{
  if (failures.count(gid))
    return {};
  auto image = tiles.get(
      {{}, gid, width, height, fg},
      [&] { return colorThumbnail(*face, gid, width, height, fg, missingSvgHooks); }, false);
  if (image->status == RasterStatus::Ready)
    return image;
  missingSvgHooks |= image->status == RasterStatus::MissingSvgHooks;
  if (image->status != RasterStatus::Failed)
    failures.emplace(gid, image->status);
  return {};
}

std::shared_ptr<const Image> EmojiThumbnails::get(int index, const string& text)
{
  int& gid = glyphs[index];
  try
  {
    if (gid == unknown)
      gid = shape(text);
    if (gid >= 0)
    {
      if (auto image = tile(gid))
        return image;
      gid = failures.count(gid) ? label : unknown;
    }
  }
  catch (const std::runtime_error&)
  {
    gid = unknown;
  }
  catch (const std::bad_alloc&)
  {
    gid = unknown;
  }
  return {};
}

RasterStatus EmojiThumbnails::probe()
{
  auto ft = face->get();
  if (!FT_HAS_COLOR(ft))
    return RasterStatus::Monochrome;
  // A missing SVG renderer rules out SVG slots, not other formats in the file.
  auto has = [&](unsigned tag)
  {
    FT_ULong len = 0;
    return !FT_Load_Sfnt_Table(ft, tag, 0, nullptr, &len) && len;
  };
  bool transient = false;
  for (auto sample : {"😀", "👍", "❤️", "🇰🇷", "👩‍💻"})
  {
    profile::checkpoint();
    int gid = shape(sample);
    if (gid < 0)
      continue;
    if (tile(gid))
      return RasterStatus::Ready;
    if (missingSvgHooks && !has(FT_MAKE_TAG('C', 'O', 'L', 'R')) && !has(FT_MAKE_TAG('C', 'B', 'D', 'T')) &&
        !has(FT_MAKE_TAG('s', 'b', 'i', 'x')))
      return RasterStatus::MissingSvgHooks;
    transient |= !failures.count(gid);
  }
  return transient ? RasterStatus::Failed : RasterStatus::Unsupported;
}

void Workspace::prepareEmojiFace()
{
  if (probed && std::all_of(emojiProbes.begin(), emojiProbes.end(),
                            [&](const Probe& p) { return fileIdentity(catalog.fonts[p.font]) == p.key; }))
  {
    if (!thumbnails.face && thumbnails.font >= 0)
      thumbnails.face = std::make_unique<Face>(catalog.fonts[thumbnails.font], 32);
    return;
  }

  probed = false;
  emojiProbes.clear();
  emojiRows.clear();
  thumbnails = {};
  bool retry = false;
  for (size_t i = 0; i < catalog.fonts.size(); ++i)
  {
    const auto& font = catalog.fonts[i];
    if (!font.color || !font.supports(0x1f600))
      continue;
    profile::checkpoint();
    emojiProbes.push_back({i, fileIdentity(font), RasterStatus::Failed});
    auto& status = emojiProbes.back().status;
    EmojiThumbnails trial;
    trial.font = int(i);
    try
    {
      trial.face = std::make_unique<Face>(font, 32);
      status = trial.probe();
    }
    catch (const std::runtime_error&)
    {
      // Opening the file or allocating the shaping buffer may succeed next time.
    }
    retry |= status == RasterStatus::Failed;
    // Prefer a demonstrated color result. Keep the first inconclusive face
    // for per-glyph trials if no better candidate exists (e.g. partial COLRv1).
    if (status == RasterStatus::Ready || (status == RasterStatus::Unsupported && thumbnails.font < 0))
      thumbnails = std::move(trial);
    if (status == RasterStatus::Ready)
      break;
  }
  if (thumbnails.face)
    thumbnails.glyphs.assign(emoji.size(), EmojiThumbnails::unknown);
  probed = !retry;
}

void Workspace::emojiGrid(Frame& f, Rect r)
{
  auto& s = f.s;
  prepareEmojiFace();
  auto& cache = thumbnails;
  auto g = f.grid(r, "emojiGrid", emojiHits.size(), 78, 74);
  if (!std::binary_search(emojiHits.begin(), emojiHits.end(), s.emojiIndex))
    s.emojiIndex = emojiHits.front();
  profile::Scope timer(profile::stats.compose);
  f.recycle(0, 0, 1);
  // Two three-row wheel steps of headroom. Never reserve memory up front.
  const size_t tileBytes = Tiles::entryBytes(EmojiThumbnails::width * EmojiThumbnails::height);
  cache.tiles.setBudget(std::clamp(size_t(g.columns) * (g.rows + 6) * tileBytes, EmojiThumbnails::smallBudget,
                                   size_t(10 * 1024 * 1024)));
  emojiRows.resize(g.rows);
  decltype(f.images) rows(g.rows);
  for (int row = 0; row < g.rows; ++row)
  {
    int begin = g.begin + row * g.columns, end = std::min(begin + g.columns, g.end);
    int slot = (g.top + row) % g.rows;
    auto& old = emojiRows[slot];
    auto pixels = old.first == begin && old.width == r.w ? old.pixels.lock() : nullptr;
    if (pixels)
      ++profile::stats.rowReuse;
    else
      old = {};
    std::shared_ptr<Image> canvas;
    bool retry = false;
    for (int j = begin; j < end; ++j)
    {
      profile::checkpoint();
      int i = emojiHits[j], left = (j - begin) * g.stride;
      Rect cell{r.x + left, r.y + row * 74, g.stride - 8, 70};
      if (i == s.emojiIndex)
      {
        f.selectedRow = slot;
        f.selectedCell = {left, 0, cell.w, cell.h};
      }
      if (!pixels && cache.face)
      {
        if (auto image = cache.get(i, emoji[i]))
        {
          if (!canvas)
            canvas = std::make_shared<Image>(r.w - 8, 74, panel, true);
          for (int k = 0; k < image->h; ++k)
            std::copy_n(image->data.begin() + k * image->w, image->w,
                        canvas->data.begin() + (17 + k) * canvas->w + left + (cell.w - image->w) / 2);
        }
        retry |= cache.glyphs[i] == EmojiThumbnails::unknown;
      }
      if (!cache.face || cache.glyphs[i] < 0)
      {
        ++profile::stats.fallbackLabels;
        f.emojiLabels.push_back(i);
        f.text(cell, emoji[i], 31, fg, false, true);
      }
      else
        ++profile::stats.colorTiles;
      f.hit(cell, [i](State& v) { v.emojiIndex = i; }, sequence(emoji[i]));
    }
    if (!pixels)
    {
      // An all-Label row needs only a solid backdrop, regardless of viewport width.
      pixels = canvas ? std::move(canvas) : std::make_shared<Image>(1, 1, panel, true);
      if (!retry)
        old = {begin, r.w, pixels};
    }
    rows[slot] = {{r.x, r.y + row * 74, r.w - 8, 74}, pixels};
  }
  f.images = std::move(rows);
}
void Workspace::unicode(Frame& f, Rect r)
{
  auto& s = f.s;
  int x = r.x, y = r.y, w = r.w;
  f.tabs({x, y, w, 40}, {"String Inspector", "Characters", "Emoji", "Builder"});
  y += 55;
  int tab = s.tab[Unicode], h = r.y + r.h - y;
  if (tab == CharactersTab)
  {
    browser(*this, f, {x, y, w, h});
    return;
  }
  if (tab == EmojiTab)
  {
    if (emoji.empty())
    {
      emoji = {"❤",
               "❤︎",
               "❤️",
               "🇰🇷",
               "🇺🇸",
               "👍",
               "👍🏽",
               "👩‍💻",
               "👨‍👩‍👧‍👦",
               "1️⃣",
               "🏳️‍🌈",
               fromCodes("1F3F4 E0067 E0062 E0065 E006E E0067 E007F")};
      examples = emoji.size();
      for (auto& seq : emojiSequences())
      {
        if (std::find(emoji.begin(), emoji.begin() + examples, seq) != emoji.begin() + examples)
          rgiExamples.insert(seq);
        else
          emoji.push_back(std::move(seq));
      }
    }
    auto origin = [&](size_t n) -> string
    {
      if (n >= examples)
        return "ICU RGI emoji";
      return rgiExamples.count(emoji[n]) ? "Example · ICU RGI" : "Example sequence";
    };
    f.field({x, y, w - 515, 35}, "emoji", "Search first character name, code or sequence");
    f.toggle({x + w - 92, y, 92, 35}, "Grid", "emojiTiles");
    f.text({x + w - 503, y, 395, 35},
           to_string(emoji.size()) + " unique   /   " +
               to_string(emoji.size() - examples + rgiExamples.size()) + " ICU RGI   /   Unicode " +
               unicodeVersion(),
           14, dim, true);
    y += 52;
    h -= 52;
    auto& hits = emojiHits;
    auto q = fold(s["emoji"]);
    if (!emojiReady || q != emojiKey)
    {
      profile::Scope timer(profile::stats.emojiSearch);
      emojiRows.clear();
      emojiReady = false;
      hits.clear();
      emojiKey = q;
      for (size_t i = 0; i < emoji.size(); ++i)
      {
        if (!(i % 128))
          profile::checkpoint();
        if (q.empty() || emoji[i].find(q) != string::npos || fold(sequence(emoji[i])).find(q) != string::npos ||
            fold(name(decode(emoji[i]).front().cp)).find(q) != string::npos)
          hits.push_back(i);
      }
      emojiReady = true;
    }
    if (hits.empty())
    {
      f.text({x, y, w, 32}, "No matching emoji", body, dim);
      return;
    }
    if (s.on("emojiTiles"))
    {
      int width = w * 2 / 3;
      emojiGrid(f, {x, y, width, h});
      x += width + section;
      w -= width + section;
      auto t = emoji[s.emojiIndex];
      f.box({x, y, w, 162}, panel, radius);
      f.text({x, y, w, 162}, t, 80, fg, false, true);
      f.text({x, y + 177, w, 32}, origin(s.emojiIndex), heading, fg, true);
      f.text({x, y + 215, w, 32}, sequence(t), 13, blue);
      f.inspect({x, y + 215, w, 32}, "Sequence", sequence(t));
      int pos = y + 265;
      if (h >= 427)
      {
        string source = "DALi Label", identity;
        if (thumbnails.face && thumbnails.glyphs[s.emojiIndex] >= 0)
        {
          const auto& font = catalog.fonts[thumbnails.font];
          auto family = thumbnails.face->get()->family_name;
          source = family ? family : font.family;
          identity = "Grid   " + font.id();
          f.conditions += identity + "\n";
        }
        else if (thumbnails.face && f.selectedRow < 0 &&
                 thumbnails.glyphs[s.emojiIndex] == EmojiThumbnails::unknown)
          source = "Not sampled";
        source += "    ·    Preview  DALi Label";
        f.text({x, y + 396, w, 30}, "Grid   ·   " + source, small, dim);
        if (!identity.empty())
          source += "\n" + identity;
        f.inspect({x, y + 396, w, 30}, "Preview source", source);
      }
      for (auto page : {Unicode, Fallback, Shaping})
      {
        f.btn({x, pos, w, 34},
              page == Unicode    ? "Inspect string"
              : page == Fallback ? "Open fallback"
                                 : "Inspect shaping",
              [t, page](State& v)
              {
                v.replaceText(t);
                v.go(page);
              });
        pos += 42;
      }
      return;
    }
    int n = h / 52, top = f.scroll({x, y, w, h}, "emoji", hits.size(), n);
    for (int j = top; j < std::min(int(hits.size()), top + n); ++j)
    {
      auto t = emoji[hits[j]];
      int pos = y + (j - top) * 52;
      f.box({x, pos, w - 12, 49}, panel, 5);
      f.text({x + 6, pos, 88, 49}, t, 25, fg, false, true);
      auto seq = sequence(t);
      f.text({x + 98, pos, w - 505, 49}, seq, 13, blue);
      f.inspect({x + 98, pos, w - 505, 49}, origin(hits[j]), seq);
      int i = 0;
      for (auto page : {Unicode, Fallback, Shaping})
      {
        f.btn({x + w - 397 + i++ * 126, pos + 8, 116, 33},
              page == Unicode    ? "Inspect"
              : page == Fallback ? "Fallback"
                                 : "Shape",
              [t, page](State& v)
              {
                v.replaceText(t);
                v.go(page);
              });
      }
    }
    return;
  }
  if (tab == StringTab)
  {
    int left = x;
    for (auto [title, part] : std::initializer_list<std::pair<string, StringSection>>{
             {"Code points", CodePoints}, {"Graphemes & runs", Runs}, {"Normalization", Normalization}})
    {
      f.btn({left, y, 166, 32}, title, [part](State& v) { v.stringSection = part; }, s.stringSection == part);
      if (s.stringSection == part)
        f.conditions += title + "\n";
      left += 174;
    }
    y += 44;
    h -= 44;
  }
  bool runs = tab == StringTab && s.stringSection == Runs;
  if (tab == BuilderTab)
  {
    builder(f, {x, y, w, h}, decode(s["text"]));
    return;
  }
  if (s.stringSection != Normalization &&
      (analyzedText != s["text"] || (runs && analysis.bidi.empty() && !s["text"].empty())))
  {
    analysis = analyze(s["text"], runs);
    analyzedText = s["text"];
  }
  if (s.stringSection == CodePoints)
    inspector(f, {x, y, w, h}, analysis);
  if (runs)
  {
    int col = w / 3;
    f.text({x, y, col, 32}, "Graphemes   /   ICU extended", 14, accent, true);
    f.text({x + col, y, col, 32}, "Script property   /   scalar range", 14, blue, true);
    f.text({x + 2 * col, y, col, 32}, "Logical bidi   /   UTF-16 range", 14, blue, true);
    Rect column{x, y + 40, col - 8, h - 40};
    int n = column.h / 30, top = f.scroll(column, "clusters", analysis.clusters.size(), n);
    for (int j = top; j < std::min(top + n, int(analysis.clusters.size())); ++j)
    {
      auto& g = analysis.clusters[j];
      f.row(column, column.y + (j - top) * 30, to_string(j), sequence(g) + "   " + g, 54);
    }
    f.rows({x + col, y + 40, col - 8, h - 40}, "scripts", analysis.scripts, 110);
    f.rows({x + 2 * col, y + 40, col - 8, h - 40}, "bidi", analysis.bidi, 110);
  }
  if (s.stringSection == Normalization)
  {
    int row = std::min(119, h / 5);
    for (auto& [k, v] : normalization(s["text"]))
    {
      auto a = analyze(v, false);
      f.box({x, y, w, row - 7}, panel, 7);
      f.text({x + 16, y, 100, row - 6}, k, 16, accent, true);
      f.text({x + 122, y, w - 480, row / 2}, v, 20);
      f.text({x + 122, y + row / 2, w - 150, row / 2 - 7}, a.sequence, 13, blue);
      f.text({x + w - 344, y, 330, row / 2},
             to_string(v.size()) + " bytes   /   " + to_string(a.clusters.size()) + " graphemes   /   " +
                 (v == s["text"] ? "Same" : "Changed"),
             14, dim);
      f.inspect({x, y, w, row - 7}, k, a.sequence + "\n" + v);
      y += row;
    }
  }
}
} // namespace explorer
