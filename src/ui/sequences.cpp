// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "workspace.h"
#include <algorithm>
#include <numeric>
#include <stdexcept>
#include <unicode/uchar.h>
#include FT_TRUETYPE_TABLES_H

namespace explorer
{
std::vector<string> emojiOptions(const string& key)
{
  if (key == "seqGroup" || key == "emojiGroup" || key == "seqVersion" || key == "emojiVersion")
  {
    const bool version = key.find("Version") != string::npos;
    auto out = version ? emojiVersions() : emojiGroups();
    out.insert(out.begin(), version ? "All versions" : "All categories");
    return out;
  }
  if (key == "seqForm" || key == "emojiForm")
    return {"Fully-qualified", "minimally-qualified", "unqualified", "component", "VS15 / VS16", "All forms"};
  if (key == "seqType")
    return {"All types", "Basic emoji", "ZWJ", "Skin tones", "Modifier", "Flag", "Tag", "Keycap"};
  if (key == "seqStatus")
    return {"All results", statusName(SequenceStatus::Single), statusName(SequenceStatus::Multiple),
            statusName(SequenceStatus::Missing), statusName(SequenceStatus::Indeterminate)};
  return {};
}

void emojiFilter(Frame& f, Rect r, const string& key, const string& label)
{
  const auto& value = f.s[key];
  auto title = value.empty() ? label : value;
  f.btn(
      r, title + "  ⌄",
      [key](State& v)
      {
        v.choice = key;
        v["choice"].clear();
        v.first["choice"] = 0;
      },
      !value.empty(), label + "   ·   " + title);
}

namespace
{
int total(const SequenceScan::Counts& counts)
{
  return std::accumulate(counts.begin(), counts.end(), 0);
}

void byVersion(Frame& f, Rect r, const SequenceScan& scan)
{
  int x = r.x, y = r.y, w = r.w;
  f.text({x, y, w, 28}, "Fully-qualified additions per release   ·   Select a row to browse", 14, dim);
  f.text({x, y + 28, w, 25}, "Counts describe HarfBuzz output. A single glyph can be a placeholder.", 13, dim);
  int width = (w - 12) / 6;
  const char* titles[] = {"Emoji", "Total", "Single", "Multiple", "Missing", "Unclear"};
  for (int i = 0; i < 6; ++i)
    f.text({x + width * i, y + 57, width, 30}, titles[i], 13, fg, true, true);
  auto versions = emojiVersions();
  int count = std::max(1, (r.h - 91) / 33);
  int start = f.scroll({x, y + 91, w, r.h - 91}, "versions", versions.size(), count);
  for (int i = start; i < std::min(start + count, int(versions.size())); ++i)
  {
    auto version = versions[i];
    auto& counts = scan.versions.at(version);
    Rect row{x, y + 91 + 33 * (i - start), w - 12, 31};
    f.box(row, version == f.s["seqVersion"] ? selected : panel, 4);
    for (int col = 0; col < 6; ++col)
    {
      auto value = col == 0 ? version : to_string(col == 1 ? total(counts) : counts[col - 2]);
      f.text({x + width * col, row.y, width, row.h}, value, 14, col == 0 ? accent : fg, col == 0, true);
    }
    f.hit(
        row,
        [version](State& v)
        {
          v["seq"] = v["seqForm"] = v["seqStatus"] = v["seqGroup"] = v["seqType"] = "";
          v["seqVersion"] = version;
          v.reset("seq");
          v.toggles.erase("seqVersions");
          v.toggles.erase("customSeq");
        },
        "Show Emoji " + version);
  }
}

string rasterLabel(const GlyphRaster& item)
{
  switch (item.status)
  {
  case RasterStatus::Ready:
    return item.color ? item.colr ? "COLRv1" : "Color bitmap" : "Monochrome";
  case RasterStatus::Empty:
    return "Empty";
  case RasterStatus::MissingSvgHooks:
    return "SVG unsupported";
  case RasterStatus::UnsupportedPaint:
    return "Unsupported paint";
  case RasterStatus::Unsupported:
    return "Unsupported format";
  case RasterStatus::OutOfMemory:
    return "Out of memory";
  default:
    return "Rasterization error";
  }
}

using Preview = SequenceScan::Preview;
string rendering(const Preview& p)
{
  bool color = false, mono = false;
  for (const auto& item : p.raster)
    if (item.status == RasterStatus::Ready)
      (item.color ? color : mono) = true;
    else if (item.status != RasterStatus::Empty)
      return rasterLabel(item);
  if (p.raster.size() != p.shape.glyphs.size() || p.raster.empty())
    return p.raster.empty() ? "Not rendered" : "Partly rendered";
  return color ? mono ? "Mixed" : "Color bitmap" : mono ? "Monochrome" : "Empty";
}

string ids(const Shape& shape)
{
  string out;
  for (auto& g : shape.glyphs)
    out += (out.empty() ? "#" : " · #") + to_string(g.id);
  return out.empty() ? "No glyphs" : out;
}

string uvs(FT_Face face, int cp, int selector)
{
  int status = FT_Face_GetCharVariantIsDefault(face, cp, selector);
  if (status < 0)
  {
    for (int i = 0; i < face->num_charmaps; ++i)
      if (FT_Get_CMap_Format(face->charmaps[i]) == 14)
        return "No UVS";
    return "No cmap 14";
  }
  return string(status ? "Default" : "Non-default") + " #" +
         to_string(FT_Face_GetCharVariantIndex(face, cp, selector));
}

string inkBounds(const GlyphRaster& r)
{
  if (!r.width)
    return {};
  return " ink(" + to_string(r.left) + "," + to_string(r.top) + ") " + to_string(r.width) + "×" +
         to_string(r.height);
}

// Compare only rendered glyph IDs. Preserve every HarfBuzz output in the inspector.
string visibleIds(const Preview& p)
{
  string result;
  if (p.shape.missing || p.raster.size() != p.shape.glyphs.size())
    return {};
  for (size_t i = 0; i < p.raster.size(); ++i)
  {
    const auto& g = p.shape.glyphs[i];
    if (p.raster[i].status == RasterStatus::Ready)
      result += "#" + to_string(g.id);
    else if (p.raster[i].status != RasterStatus::Empty || g.ax || g.ay)
      return {};
  }
  return result;
}

string role(int cp)
{
  if (cp == 0x200d)
    return "ZWJ";
  if (cp == 0xfe0e)
    return "VS15";
  if (cp == 0xfe0f)
    return "VS16";
  if (cp >= 0xe0020 && cp <= 0xe007f)
    return "Tag";
  if (cp >= 0x1f3fb && cp <= 0x1f3ff)
    return "Modifier";
  if (cp >= 0x1f1e6 && cp <= 0x1f1ff)
    return "Regional indicator";
  return {};
}

void glyphLink(Frame& f, Rect rect, unsigned id)
{
  f.btn(
      rect, "#" + to_string(id) + "  →",
      [id](State& v)
      {
        v.toggles.insert("byId");
        v.toggles.erase("enlarge");
        v["glyph"] = to_string(id);
        v["glyphBlock"].clear();
        v.reset("glyph");
        v.go(Fonts, GlyphsTab);
      },
      false, "Open Glyph Inspector");
}

void glyphRows(Rows& rows, const Preview& p, size_t i)
{
  const auto& g = p.shape.glyphs[i];
  auto pair = [](int x, int y) { return number(x / 64., 4) + "," + number(y / 64., 4); };
  string format = i < p.raster.size() ? rasterLabel(p.raster[i]) : "Not rendered";
  string bounds = i < p.raster.size() ? inkBounds(p.raster[i]) : "";
  rows.emplace_back("GID " + to_string(g.id),
                    string(g.id ? "" : "Missing   ·   ") + format + "   ·   byte " + to_string(g.cluster));
  rows.emplace_back("Position", "adv(" + pair(g.ax, g.ay) + ") off(" + pair(g.dx, g.dy) + ") px" + bounds);
}

// Only the selected run and, where relevant, its base/VS15/VS16 comparison.
void inspector(Frame& f, Rect r, const Font& font, Face& face, const Params& params, SequenceScan& scan,
               const string& text, const Emoji* e)
{
  auto points = decode(text);
  const int baseCp = points.front().cp;
  bool variation = points.size() == 2 && (points[1].cp == 0xfe0e || points[1].cp == 0xfe0f);
  if (points.size() == 1)
  {
    variation = (e && e->variationBase) || FT_Face_GetCharVariantIsDefault(face.get(), baseCp, 0xfe0f) >= 0 ||
                FT_Face_GetCharVariantIsDefault(face.get(), baseCp, 0xfe0e) >= 0;
    if (!e && !variation)
    {
      const auto pair = text + utf8(0xfe0f);
      for (int i = 0; i < emojiCount() && !variation; ++i)
        variation = emojiAt(i).variation && pair == emojiAt(i).text;
    }
  }
  int selectedVariant = variation && points.size() == 2 ? points[1].cp - 0xfe0d : 0;
  int x = r.x, y = r.y, w = r.w;
  auto& previews = scan.previews;
  int n = variation ? 3 : 1, width = w / n;
  int height = std::clamp(r.h / 5, 50, 124);
  if (variation)
    height = std::max(32, std::min(height, r.h - 262));
  if (int(previews.size()) != n || previews[selectedVariant].text != text ||
      previews.front().image->w != width - 4 || previews.front().image->h != height ||
      std::any_of(previews.begin(), previews.end(), [](const Preview& a) { return a.image->retryable(); }))
  {
    std::vector<Preview> next(n);
    for (int j = 0; j < n; ++j)
    {
      auto& p = next[j];
      p.text = variation ? utf8(baseCp) + (j ? utf8(0xfe0d + j) : "") : text;
      scan.preview(p, face, params, width - 4, height, variation ? nullptr : &points);
    }
    previews = std::move(next);
  }
  const auto& p = previews[selectedVariant];
  auto& shape = p.shape;
  string title = e ? e->name : "Custom sequence";
  string codes = sequence(text);
  string status = statusName(sequenceStatus(shape, text));
  Rows info{{"Sequence", codes}};
  if (e)
    info.emplace_back("Emoji", e->summary());
  info.emplace_back("Shaping", status + "   ·   " + to_string(shape.glyphs.size()) +
                                   (shape.glyphs.size() == 1 ? " glyph" : " glyphs"));
  info.emplace_back("Rendering", rendering(p));
  f.text({x, y, w, 27}, title, 16, fg, true);
  f.inspect({x, y, w, 27}, "Name", title);
  y += 28;
  f.text({x, y, w, 23}, codes, 13, blue);
  f.inspect({x, y, w, 23}, "Input", codes);
  y += 26;
  auto base = variation ? visibleIds(previews.front()) : string();
  for (int j = 0; j < n; ++j)
  {
    auto& a = previews[j];
    int left = x + j * width;
    f.images.push_back({{left, y, width - 4, height}, a.image});
    if (variation)
    {
      string label = j ? "VS" + to_string(14 + j) : "Base";
      auto mapping =
          j ? uvs(face.get(), baseCp, 0xfe0d + j) : "cmap #" + to_string(FT_Get_Char_Index(face.get(), baseCp));
      auto gids = ids(a.shape), format = rendering(a);
      string desc = label + "   " + gids;
      f.text({left, y + height, width - 4, 21}, desc, 12, j == selectedVariant ? accent : fg, true, true);
      f.text({left, y + height + 21, width - 4, 19}, mapping, 11, dim, false, true);
      f.text({left, y + height + 40, width - 4, 19}, format, 11, dim, false, true);
      auto visible = j ? visibleIds(a) : base;
      string change = j == 0                            ? "Visible GIDs"
                      : base.empty() || visible.empty() ? "Unclear"
                      : visible == base                 ? "Same as base"
                                                        : "Different";
      f.text({left, y + height + 59, width - 4, 18}, change, 11, dim, false, true);
      auto line = gids + "   ·   " + mapping + "   ·   " + format + "   ·   " + change + "   ·   advance (" +
                  number(a.shape.x / 64., 4) + ", " + number(a.shape.y / 64., 4) + ") px";
      for (const auto& glyph : a.raster)
        line += inkBounds(glyph);
      info.emplace_back(label, line);
      f.hit(
          {left, y, width - 4, height + 77},
          [t = a.text](State& v)
          {
            v["seqCustom"] = sequence(t);
            v.toggles.insert("customSeq");
            v.first["seqInfo"] = 0;
          },
          line);
    }
  }
  y += height + (variation ? 80 : 4);
  string glyphCount = shape.glyphs.size() == 1 ? "" : " (" + to_string(shape.glyphs.size()) + ")";
  f.text({x, y, w, 26}, status + glyphCount + "    ·    " + rendering(p), 14,
         shape.missing || p.image->status != RasterStatus::Ready ? warning : accent, true);
  y += 30;
  if (!p.observation.empty())
  {
    f.text({x, y, w, 23}, p.observation, 13, fg, true);
    f.inspect({x, y, w, 23}, p.observation, p.evidence.empty() ? p.observation : p.evidence);
    info.emplace_back("Observation", p.observation);
    if (!p.evidence.empty())
      info.emplace_back("Evidence", p.evidence);
    y += 24;
  }
  if (e)
  {
    auto meta = e->summary();
    f.text({x, y, w, 22}, meta, 12, dim);
    f.inspect({x, y, w, 22}, "Catalog", e->description());
    y += 25;
  }
  int cw = w / 4;
  f.btn({x, y, cw - 4, 29}, "Copy", [text](State& v) { v.copy = text; }, false, "Copy sequence");
  f.btn({x + cw, y, cw - 4, 29}, "Codes", [codes](State& v) { v.copy = codes; }, false, "Copy code points");
  f.btn(
      {x + 3 * cw, y, cw - 4, 29}, "Shape →",
      [text](State& v)
      {
        v.replaceText(text);
        v["path"] = v["index"] = v["pinAxes"] = "";
        v.go(Shaping);
      },
      false, "Inspect shaping on this face");
  int actions = y;
  y += 36;

  Rows rows;
  for (size_t i = 0; i < shape.glyphs.size(); ++i)
    glyphRows(rows, p, i);
  for (auto point : points)
  {
    string kind = role(point.cp);
    auto character = u_isdefined(point.cp) ? name(point.cp) : "Unassigned in ICU Unicode " + unicodeVersion();
    rows.emplace_back(code(point.cp), (kind.empty() ? "" : kind + "   ·   ") + character);
  }
  if (e)
    rows.emplace_back("Group", string(e->group) + " / " + e->subgroup);
  rows.emplace_back("Face", font.id());
  rows.emplace_back("Size", to_string(face.pixels()) + " ppem   ·   " +
                                (params.axes.empty() ? "Default axes" : params.axes));
  rows.emplace_back("Run", shape.script + "   ·   " + shape.language + "   ·   " + shape.direction);
  rows.emplace_back("Features", params.features.empty() ? "HarfBuzz defaults" : params.features);
  rows.emplace_back("Ink", "Glyph-relative x, y (down), width × height in unscaled pixels");
  rows.emplace_back("Clusters", "UTF-8 bytes   ·   level " + to_string(params.level));
  rows.emplace_back("Ignorables", "HarfBuzz default handling");
  rows.emplace_back("ICU", "Unicode " + unicodeVersion() + " character names");
  rows.emplace_back("Interpretation", "Glyph count alone cannot establish emoji support.");
  if (variation)
    rows.emplace_back(
        "UVS", "No UVS means no explicit entry in cmap 14. Matching GIDs cannot prove a selector was ignored.");
  string report = title + "\n" + flatten(info) + flatten(rows);
  f.conditions += report + "\n";
  f.btn(
      {x + 2 * cw, actions, cw - 4, 29}, "Report", [report](State& v) { v.copy = report; }, false,
      "Copy full analysis");
  int count = std::max(1, (r.y + r.h - y) / 32);
  int first = f.scroll({x, y, w, r.y + r.h - y}, "seqInfo", rows.size(), count);
  for (int i = first; i < std::min(int(rows.size()), first + count); ++i)
  {
    int top = y + (i - first) * 32;
    if (i < int(shape.glyphs.size() * 2))
    {
      if (i % 2 == 0)
      {
        glyphLink(f, {x, top, 88, 28}, shape.glyphs[i / 2].id);
        f.row({x + 92, top, w - 92, 30}, top, rows[i].first, rows[i].second, 0);
      }
      else
      {
        f.text({x + 5, top, w - 18, 30}, rows[i].second, 12, dim);
        f.inspect({x, top, w - 10, 30}, "Position", rows[i].second);
      }
    }
    else
      f.row({x, top, w, 30}, top, rows[i].first, rows[i].second, 92);
  }
}
} // namespace

void Workspace::sequences(Frame& f, Rect r, const Font& font, Face& face)
{
  int x = r.x, y = r.y, w = r.w;
  auto& s = f.s;
  bool list = s.on("seqList"), versions = s.on("seqVersions"), custom = s.on("customSeq");
  if (versions)
    f.text({x, y, w - 113, 32}, string("Emoji ") + emojiRelease() + "   ·   Shaping by version", 18, fg, true);
  else
  {
    f.field({x, y, w - 281, 32}, custom ? "seqCustom" : "seq",
            custom ? "Paste text or U+1F469 200D 1F4BB" : "Search emoji, name or code points");
    f.toggle({x + w - 274, y, 92, 32}, "Custom", "customSeq");
    f.toggle({x + w - 68, y, 68, 32}, "List", "seqList");
  }
  f.toggle({x + w - (versions ? 100 : 175), y, 100, 32}, versions ? "‹  Browse" : "Versions", "seqVersions");
  y += 40;
  auto params = f.params();
  params.axes = s["axes"];
  if (scan.key != params.shapeKey())
  {
    scan.analyze(face, params);
    emojiKey.clear();
    gridTiles.clear();
  }
  if (scan.foreground != s.foreground)
  {
    scan.foreground = s.foreground;
    scan.previews.clear();
    emojiRows.clear();
  }
  if (versions)
  {
    byVersion(f, {x, y, w, r.y + r.h - y}, scan);
    return;
  }
  int width = (w + 6) / 5;
  emojiFilter(f, {x, y, width - 6, 31}, "seqGroup", "Category");
  emojiFilter(f, {x + width, y, width - 6, 31}, "seqVersion", "Version");
  emojiFilter(f, {x + 2 * width, y, width - 6, 31}, "seqType", "Type");
  emojiFilter(f, {x + 3 * width, y, width - 6, 31}, "seqForm", "Fully-qualified");
  emojiFilter(f, {x + 4 * width, y, w - 4 * width, 31}, "seqStatus", "Result");
  y += 35;
  filterEmoji(s, true);
  SequenceScan::Counts counts{};
  for (int i : emojiHits)
    ++counts[int(scan.results[i])];
  string summary = string("Emoji ") + emojiRelease() + "    /    " + to_string(total(counts)) +
                   "    ·    Single " + to_string(counts[0]) + "    Multiple " + to_string(counts[1]) +
                   "    Missing " + to_string(counts[2]) + "    Unclear " + to_string(counts[3]);
  f.text({x, y, w, 28}, summary, 13, dim, true);
  f.inspect({x, y, w, 28}, "Shaping",
            summary + "\nCurrent filter, selected face only. Glyph counts cannot establish semantic support.");
  y += 34;
  int h = r.y + r.h - y;
  int left = std::min(w - 321, w * 54 / 100);
  Rect detail{x + left + section, y, w - left - section, h};
  if (emojiHits.empty())
    f.text({x, y, left, 36}, "No matching sequences", 14, dim);
  else if (!list)
    emojiGrid(f, {x, y, left, h}, &params);
  else
  {
    int count = h / 54;
    int first = f.scroll({x, y, left, h}, "seqList", emojiHits.size(), count);
    for (int j = first; j < std::min(first + count, int(emojiHits.size())); ++j)
    {
      int i = emojiHits[j];
      auto e = emojiAt(i);
      Rect row{x, y + (j - first) * 54, left - 10, 51};
      f.box(row, i == s.seqIndex && !custom ? selected : panel, 4);
      auto image = gridTiles.get({"seq", unsigned(i), 44, 36, s.foreground},
                                 [&] { return sequenceTile(face, params, e.text, s.foreground); });
      f.images.push_back({{x + 5, row.y + 7, 44, 36}, image});
      f.text({x + 56, row.y, left - 72, 26}, e.name, 13, fg, true);
      string result = statusName(scan.results[i]);
      if (image->status != RasterStatus::Ready)
        result += " · " + rasterLabel({image->status, false, false});
      f.text({x + 56, row.y + 24, left - 72, 24}, result + "    " + sequence(e.text), 12, dim);
      f.hit(
          row,
          [i](State& v)
          {
            v.seqIndex = i;
            v.first["seqInfo"] = 0;
            v.toggles.erase("customSeq");
          },
          e.name);
    }
  }
  if (custom)
  {
    string t = s["seqCustom"];
    if (t.empty())
    {
      f.text({detail.x, y, detail.w, 36}, "Enter a custom sequence above", 14, dim);
      return;
    }
    if (t.rfind("U+", 0) == 0 || t.rfind("u+", 0) == 0 || t.rfind("0x", 0) == 0 || t.rfind("0X", 0) == 0)
      t = fromCodes(t);
    if (decode(t).size() > 256)
      throw std::invalid_argument("Custom sequence limit is 256 code points");
    inspector(f, detail, font, face, params, scan, t, nullptr);
  }
  else if (!emojiHits.empty())
  {
    auto e = emojiAt(s.seqIndex);
    inspector(f, detail, font, face, params, scan, e.text, &e);
  }
}
} // namespace explorer
