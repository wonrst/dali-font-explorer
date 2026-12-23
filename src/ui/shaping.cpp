// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "workspace.h"
#include <algorithm>
namespace explorer
{
namespace
{
void faceInput(Frame& f, Rect r, const Font& selected, const string& suffix)
{
  int x = r.x, y = r.y, w = r.w;
  auto path = "path" + suffix, idx = "index" + suffix;
  bool pinned = f.s.pinned(suffix);
  f.text({x, y, 86, 34}, (suffix.empty() ? string("A") : string("B")) + (pinned ? " · Pinned" : " · Auto"), 14,
         accent, true)
      .action = true;
  int fields = x + 90;
  if (!suffix.empty())
  {
    f.languageField({fields, y, 137, 34}, true);
    fields += 145;
  }
  f.field({fields, y, x + w - 145 - fields, 34}, "features" + suffix, "Features   liga=1,kern=0");
  if (f.s.on("shapeOptions"))
  {
    f.field({x, y + 42, w - 375, 34}, path, "Selected: " + selected.file);
    f.field({x + w - 368, y + 42, 81, 34}, idx, "#" + to_string(selected.index));
    f.field({x + w - 280, y + 42, 280, 34}, suffix.empty() ? (pinned ? "pinAxes" : "axes") : "axesB",
            "Axes   wght=500");
  }
  f.btn(
      {x + w - 137, y, 76, 34}, "Pin",
      [file = selected.file, id = selected.index, path, idx, suffix, axes = selected.variations](State& v)
      {
        v[path] = file;
        v[idx] = to_string(id);
        v[suffix.empty() ? "pinAxes" : "axesB"] = v["axes"].empty() ? axes : v["axes"];
      },
      pinned, "Use the currently selected face even after changing fonts");
  f.btn(
      {x + w - 54, y, 54, 34}, "Auto",
      [path, idx, suffix](State& v) { v[path] = v[idx] = v[suffix.empty() ? "pinAxes" : "axesB"] = ""; },
      !pinned, "Follow the selected font");
}
Font resolve(State& s, const Font& font, const string& suffix)
{
  auto f = font;
  if (s["path" + suffix].empty() && !s["index" + suffix].empty())
    s["path" + suffix] = font.file;
  if (!s["path" + suffix].empty())
  {
    f.file = s["path" + suffix];
    f.index = 0;
    f.variations.clear();
  }
  if (!s["index" + suffix].empty())
    f.index = integer(s["index" + suffix], 0, INT32_MAX, "Face index");
  if (f.index != font.index)
    f.variations.clear();
  return f;
}
void target(Frame& f, Rect r, const Font& resolved, const Face& face, const string& side, const string& suffix)
{
  auto ft = face.get();
  auto mode = f.s.pinned(suffix) ? "Pinned" : "Auto";
  string detail = side + " · " + mode + "   " + (ft->family_name ? ft->family_name : "Unknown") + " " +
                  (ft->style_name ? ft->style_name : "") + "   #" + to_string(resolved.index);
  f.text(r, detail, 13, accent, true);
  f.text({r.x, r.y + 25, r.w, 22}, resolved.file, 12, dim);
  f.inspect({r.x, r.y, r.w, 47}, "Analysis face", detail + "\n" + resolved.file + "\n" + face.axisInfo);
}
void changeFeature(string& features, const string& feature, int value = -1)
{
  string out;
  auto tag = hb_tag_from_string(feature.c_str(), -1);
  int next = 0;
  for (const auto& t : split(features, ','))
  {
    // A comparison overrides every range and spelling of its tag only.
    hb_feature_t parsed;
    if (value >= 0 && hb_feature_from_string(t.c_str(), -1, &parsed) && parsed.tag == tag)
      continue;
    if (t == feature + "=0")
      next = 1;
    else if (t == feature + "=1")
      next = -1;
    else if (t != feature)
      out += (out.empty() ? "" : ",") + t;
  }
  if (value >= 0)
    next = value;
  if (next >= 0)
    out += (out.empty() ? "" : ",") + feature + "=" + to_string(next);
  features = std::move(out);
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
// The current run already identifies face, axes, size, text and shaping options.
// Only reuse its pixels while a frame still owns them.
std::shared_ptr<const Image> runImage(Workspace::Shaped& run, const Face& face, Rect r, const Paint& p)
{
  auto image = run.preview.lock();
  auto paint = std::make_tuple(p.bg, p.fg, p.baseline, p.metrics);
  if (!image || image->w != r.w || image->h != r.h || run.paint != paint || image->retryable())
  {
    image = std::make_shared<const Image>(render(face, run.result, r.w, r.h, p));
    run.preview = image;
    run.paint = paint;
  }
  return image;
}

void output(Frame& f, Rect r, const Face& face, Workspace::Shaped& cached, Tiles& tiles)
{
  auto& s = f.s;
  const auto& a = cached.result;
  int x = r.x, y = r.y, w = r.w;
  f.text({x, y, w, 29}, summary(a, face.pixels()), 14, a.missing ? warning : accent, true);
  y += 35;
  int ph = std::clamp(r.h / 5, 60, 110);
  Rect preview{x, y, w, ph};
  f.image(preview, runImage(cached, face, preview, f.paint()));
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
    if (tile->status != RasterStatus::Ready && tile->status != RasterStatus::Empty)
      f.text({x, pos, 45, 42}, "!", 13, warning, true, true);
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
    auto codes = sequence(input);
    f.hit(
        {x, pos, w - 12, 47},
        [info = glyphText(g) + "\n" + codes + "\n" + flatten(face.glyphDetails(g.id))](State& v)
        {
          v.details = info;
          v.first["detail"] = 0;
        },
        codes + "   •   Glyph metrics");
  }
  if (strip)
    f.image({x + 1, y + 36, strip->w, strip->h}, std::move(*strip));
}
void compareShapes(Frame& f, Rect r, const Face& fa, Workspace::Shaped& run, const Face& fb, const Shape& b)
{
  const auto& a = run.result;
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
    Rect preview{left, y + 35, col, ph};
    if (&shape == &a)
      f.image(preview, runImage(run, fa, preview, f.paint()));
    else
      f.image(preview, render(face, shape, col, ph, f.paint()));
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
void State::compareFeature(const string& tag)
{
  changeFeature(input["features"], tag, 1);
  changeFeature(input["featuresB"], tag, 0);
}

void Workspace::shaping(Frame& f, Rect r, const Font& font)
{
  int x = r.x, y = r.y, w = r.w;
  auto& s = f.s;
  f.tabs({x, y, 290, 38}, {"Shape", "Compare A / B"});
  bool advanced = s.on("shapeOptions"), compare = s.tab[Shaping] == 1;
  f.toggle({x + w - 391, y, 125, 33}, "Advanced", "shapeOptions");
  if (compare)
    f.btn({x + w - 525, y, 126, 33}, "Copy A to B",
          [](State& v)
          {
            v["axesB"] = v[v.pinned() ? "pinAxes" : "axes"];
            for (string key : {"path", "index", "lang", "direction", "features"})
              v[key + "B"] = v[key];
            v.first["diff"] = 0;
          });
  f.presetButton({x + w - 258, y, 125, 33});
  f.btn({x + w - 123, y, 123, 33}, "Reset options",
        [](State& v)
        {
          for (auto k : {"direction", "script", "level", "pinAxes", "features", "path", "index", "pathB",
                         "indexB", "langB", "directionB", "axesB"})
            v[k] = "";
          v["featuresB"] = "liga=0,kern=0";
        });
  y += 51;
  faceInput(f, {x, y, w, 34}, font, "");
  y += advanced ? 84 : 42;
  if (advanced)
  {
    f.field({x, y, 130, 34}, "script", "Script   Latn");
    f.field({x + 138, y, 155, 34}, "direction", "ltr / rtl / ttb");
    f.field({x + 301, y, 117, 34}, "level", "Level 0–2");
    if (compare)
    {
      f.field({x + 426, y, 155, 34}, "directionB", "Direction B");
      f.text({x + 592, y, w - 592, 34}, "Shared script, cluster level and size", 13, dim);
    }
    y += 42;
  }
  if (compare)
  {
    faceInput(f, {x, y, w, 34}, font, "B");
    y += advanced ? 84 : 42;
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
          {x + i++ * 82, y, 76, 30}, label, [feature](State& v) { changeFeature(v["features"], feature); },
          label != feature, "Cycle default / off / on");
    }
    f.text({x + 667, y, w - 667, 30}, "One HarfBuzz buffer", 13, dim);
    y += 38;
  }
  auto p = f.params();
  f.conditions += "Script " + p.script + "   Level " + to_string(p.level) + "   Axes A " + p.axes + "\n";
  if (compare)
    f.conditions += "Axes B " + s["axesB"] + "\n";
  auto source = resolve(s, font, "");
  auto& fa = face(source, p.pixels, p.axes);
  auto key = p.shapeKey();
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
  if (!fa.axisInfo.empty() && !compare)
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
    auto other = resolve(s, font, "B");
    std::optional<Face> separate;
    if (!source.sameFace(other) || p.axes != b.axes)
      separate.emplace(other, b.pixels, b.axes);
    auto& fb = separate ? *separate : fa;
    int col = (w - 16) / 2;
    target(f, {x, y, col, 26}, source, fa, "A", "");
    target(f, {x + col + 16, y, col, 26}, other, fb, "B", "B");
    y += 50;
    Rect area{x, y, w, r.y + r.h - y};
    if (!separate && key == b.shapeKey())
      compareShapes(f, area, fa, shaped, fb, a);
    else
      compareShapes(f, area, fa, shaped, fb, fb.shape(s["text"], b));
  }
  else
  {
    target(f, {x, y, w, 26}, source, fa, "A", "");
    y += 50;
    output(f, {x, y, w, r.y + r.h - y}, fa, shaped, gridTiles);
  }
}
} // namespace explorer
