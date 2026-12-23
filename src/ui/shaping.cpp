// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "workspace.h"
#include <algorithm>
#include <stdexcept>
namespace explorer
{
namespace
{
void faceInput(Frame& f, Rect r, const Font& selected, const string& suffix)
{
  int x = r.x, y = r.y, w = r.w;
  auto path = "path" + suffix, idx = "index" + suffix;
  f.field({x, y, w - 226, 34}, path, "Selected: " + selected.file);
  f.field({x + w - 219, y, 74, 34}, idx, "#" + to_string(selected.index));
  f.btn(
      {x + w - 137, y, 76, 34}, "Pin",
      [file = selected.file, id = selected.index, path, idx](State& v)
      {
        v[path] = file;
        v[idx] = to_string(id);
      },
      false, "Use the currently selected face even after changing fonts");
  f.btn(
      {x + w - 54, y, 54, 34}, "Auto", [path, idx](State& v) { v[path] = v[idx] = ""; }, false,
      "Follow the selected font");
}
Font resolve(State& s, const Font& font, const string& suffix)
{
  auto f = font;
  if (!s["path" + suffix].empty())
  {
    f.file = s["path" + suffix];
    f.index = 0;
    f.variations.clear();
  }
  if (!s["index" + suffix].empty())
    f.index = integer(s["index" + suffix], 0, INT32_MAX, "Face index");
  return f;
}
void changeFeature(State& s, const string& feature)
{
  string replacement, others;
  for (auto& t : split(s["features"], ','))
  {
    if (t == feature + "=0")
      replacement = feature + "=1";
    else if (t == feature + "=1")
      replacement = "-";
    else if (t != feature)
      others += (others.empty() ? "" : ",") + t;
  }
  if (replacement != "-")
    others += (others.empty() ? "" : ",") + (replacement.empty() ? feature + "=0" : replacement);
  s["features"] = others;
}
string pairPx(int64_t x, int64_t y)
{
  return number(x / 64., 5) + ", " + number(y / 64., 5);
}
string summary(const Shape& a, int px)
{
  return a.script + "   " + a.direction + "   " + a.language + "    /    " + to_string(px) + " px    /    " +
         to_string(a.glyphs.size()) + " glyphs    /    advance (" + pairPx(a.x, a.y) + ") px    /    " +
         to_string(a.missing) + " missing";
}
string glyphText(const Glyph& g)
{
  return "#" + to_string(g.id) + "   cl " + to_string(g.cluster) + "   adv (" + pairPx(g.ax, g.ay) +
         ")   offset (" + pairPx(g.dx, g.dy) + ")";
}
void output(Frame& f, Rect r, const Face& face, const Workspace::Shaped& cached, Tiles& tiles)
{
  auto& s = f.s;
  const auto& a = cached.result;
  int x = r.x, y = r.y, w = r.w;
  f.text({x, y, w, 29}, summary(a, face.pixels()), 14, a.missing ? warning : accent, true);
  y += 35;
  int ph = std::clamp(r.h / 5, 60, 110);
  f.image({x, y, w, ph}, render(face, a, w, ph, f.paint()));
  y += ph + 10;
  const auto& seq = cached.sequence;
  f.text({x, y, w, 29}, seq, 13, blue);
  f.inspect({x, y, w, 29}, "Input", seq);
  y += 37;
  f.text({x, y, w, 24},
         "Clusters are UTF-8 byte offsets. Input ranges use the next distinct cluster in logical order. "
         "Positions in pixels.",
         13, dim);
  y += 32;
  const auto& boundaries = cached.boundaries;
  int widths[] = {54, 71, 88, w - 700, 103, 103, 103, 103, 61};
  const char* labels[] = {"Glyph", "ID",       "Cluster",  "Input span", "X adv",
                          "Y adv", "X offset", "Y offset", "Flags"};
  int n = (r.y + r.h - y - 36) / 48,
      start = f.scroll({x, y + 36, w, r.y + r.h - y - 36}, "output", a.glyphs.size(), n);
  const int rows = std::min(n, int(a.glyphs.size()) - start);
  std::optional<Image> strip;
  if (rows > 0)
    strip.emplace(45, rows * 48, base);
  for (int i = -1; i < rows; ++i)
  {
    int pos = y + (i < 0 ? 0 : 36 + i * 48), xx = x;
    if (i < 0)
    {
      f.box({x, pos, w - 13, 32}, button, 4);
      for (int j = 0; j < 9; ++j)
      {
        f.text({xx + 6, pos, widths[j] - 8, 32}, labels[j], 13, dim, true);
        xx += widths[j];
      }
      f.recycle(start, rows, 8);
      continue;
    }
    auto& g = a.glyphs[start + i];
    unsigned end = *std::upper_bound(boundaries.begin(), boundaries.end(), g.cluster);
    string input = s["text"].substr(g.cluster, end - g.cluster);
    string span = to_string(g.cluster) + "…" + to_string(end) + "   " + input;
    string values[] = {"",
                       to_string(g.id),
                       to_string(g.cluster),
                       span,
                       number(g.ax / 64., 5),
                       number(g.ay / 64., 5),
                       number(g.dx / 64., 5),
                       number(g.dy / 64., 5),
                       "0x" + hex(g.flags, 2)};
    auto tile =
        tiles.get({"", g.id, 45, 40, panel}, [&] { return glyphImage(face, g.id, 45, 40, {panel, fg}); });
    std::copy(tile->data.begin(), tile->data.end(), strip->data.begin() + (48 * i + 3) * strip->w);
    strip->bands.push_back({0, float(48 * i + 47), 45, 1, line});
    f.box({x, pos + 47, w - 13, 1}, line);
    for (int j = 0; j < 9; ++j)
    {
      if (j)
        f.text({xx + 6, pos, widths[j] - 8, 46}, values[j], 13,
               !g.id ? warning : (j == 2 || j == 3 ? accent : fg));
      xx += widths[j];
    }
    f.hit(
        {x, pos, w - 12, 47},
        [info = glyphText(g) + "\n" + sequence(input) + "\n" + flatten(face.glyphDetails(g.id))](State& v)
        {
          v.details = info;
          v.first["detail"] = 0;
        },
        sequence(input) + "   •   Glyph metrics");
  }
  if (strip)
    f.image({x + 1, y + 36, strip->w, strip->h}, std::move(*strip));
}
void compareShapes(Frame& f, Rect r, const Face& fa, const Shape& a, const Face& fb, const Shape& b)
{
  int x = r.x, y = r.y, w = r.w, col = (w - 16) / 2;
  int ph = std::clamp(r.h / 4, 55, 107);
  for (int i = 0; i < 2; ++i)
  {
    auto& shape = i ? b : a;
    const Face& face = i ? fb : fa;
    int left = x + i * (col + 16);
    auto info = summary(shape, face.pixels());
    auto compact = shape.script + "   " + shape.direction + "   " + shape.language + "    /    " +
                   to_string(shape.glyphs.size()) + " glyphs    /    (" + pairPx(shape.x, shape.y) +
                   ") px    /    " + to_string(shape.missing) + " missing";
    f.text({left, y, col, 30}, compact, 13, i ? blue : accent, true);
    f.inspect({left, y, col, 30}, "Conditions", info);
    f.image({left, y + 35, col, ph}, render(face, shape, col, ph, f.paint()));
  }
  y += ph + 45;
  f.text({x, y, w, 28},
         "By output order   /   Glyph ID, UTF-8 cluster, advances and offsets in px    •    Highlighted rows "
         "differ",
         13, dim);
  y += 38;
  int count = std::max(a.glyphs.size(), b.glyphs.size()), h = r.y + r.h - y, n = h / 36;
  int start = f.scroll({x, y, w, h}, "diff", count, n);
  for (int i = start; i < std::min(count, start + n); ++i)
  {
    auto row = [&](const Shape& shape)
    { return i < int(shape.glyphs.size()) ? glyphText(shape.glyphs[i]) : "—"; };
    string u = row(a), v = row(b);
    int pos = y + (i - start) * 36;
    for (int j = 0; j < 2; ++j)
    {
      Rect cell{x + j * (col + 16), pos, col - 12, 34};
      f.box(cell, u == v ? panel : changed, 4);
      f.text({cell.x + 9, cell.y, cell.w - 12, 34}, j ? v : u, 13, u == v ? fg : warning);
      f.inspect(cell, "Glyph", j ? v : u);
    }
  }
}
} // namespace
void Workspace::shaping(Frame& f, Rect r, const Font& font)
{
  int x = r.x, y = r.y, w = r.w;
  auto& s = f.s;
  f.tabs({x, y, 290, 38}, {"Shape", "Compare A / B"});
  f.btn({x + w - 258, y, 125, 33}, "Ligature test",
        [](State& v)
        {
          v["text"] = "office AV";
          v.reset("text");
        });
  f.btn({x + w - 123, y, 123, 33}, "Reset options",
        [](State& v)
        {
          for (auto k : {"direction", "script", "level", "axes", "features", "path", "index", "pathB", "indexB",
                         "langB", "directionB", "axesB"})
            v[k] = "";
          v["featuresB"] = "liga=0,kern=0";
        });
  bool compare = s.tab[Shaping] == 1;
  y += 51;
  f.text({x, y, 30, 34}, "A", 16, accent, true);
  faceInput(f, {x + 29, y, w - 29, 34}, font, "");
  y += 43;
  f.field({x, y, 120, 34}, "script", "Script: Latn");
  f.field({x + 128, y, 124, 34}, "direction", "ltr / rtl / ttb");
  f.field({x + 260, y, 111, 34}, "level", "Level 0–2");
  f.field({x + 379, y, 195, 34}, "axes", "Axes: wght=500");
  f.field({x + 582, y, w - 582, 34}, "features", "Features: liga=1,kern=0");
  y += 44;
  if (compare)
  {
    f.text({x, y, 30, 34}, "B", 16, blue, true);
    faceInput(f, {x + 29, y, w - 29, 34}, font, "B");
    y += 43;
    f.field({x, y, 162, 34}, "langB", "Language B");
    f.field({x + 170, y, 137, 34}, "directionB", "Direction B");
    f.field({x + 315, y, 217, 34}, "axesB", "Axes B");
    f.field({x + 540, y, w - 540, 34}, "featuresB", "Features B");
    y += 44;
  }
  else
  {
    int i = 0;
    for (string feature : {"liga", "clig", "kern", "locl", "calt", "ccmp", "mark", "mkmk"})
    {
      string label = feature;
      for (auto& a : split(s["features"], ','))
        if (a == feature + "=0" || a == feature + "=1")
          label = a;
      f.btn(
          {x + i++ * 82, y, 76, 30}, label, [feature](State& v) { changeFeature(v, feature); },
          label != feature, "Cycle default / off / on");
    }
    f.text({x + 667, y, w - 667, 30}, "One HarfBuzz buffer", 13, dim);
    y += 38;
  }
  auto p = f.params();
  auto& fa = face(resolve(s, font, ""), p.pixels, p.axes);
  auto key = p.language + '\0' + p.script + '\0' + p.direction + '\0' + p.features + '\0' + to_string(p.level);
  if (key != shaped.key || shaped.text != s["text"])
  {
    Shaped next;
    next.key = key;
    next.text = s["text"];
    next.result = fa.shape(next.text, p);
    next.sequence = sequence(next.text);
    for (auto& glyph : next.result.glyphs)
      next.boundaries.push_back(glyph.cluster);
    next.boundaries.push_back(next.text.size());
    std::sort(next.boundaries.begin(), next.boundaries.end());
    shaped = std::move(next);
  }
  auto& a = shaped.result;
  if (!fa.axisInfo.empty())
  {
    f.text({x, y, w, 27}, fa.axisInfo, 13, blue);
    y += 29;
  }
  if (compare)
  {
    auto b = p;
    b.features = s["featuresB"];
    b.axes = s["axesB"];
    b.language = s["langB"];
    b.direction = s["directionB"];
    Face fb(resolve(s, font, "B"), b.pixels, b.axes);
    compareShapes(f, {x, y, w, r.y + r.h - y}, fa, a, fb, fb.shape(s["text"], b));
  }
  else
    output(f, {x, y, w, r.y + r.h - y}, fa, shaped, gridTiles);
}
} // namespace explorer
