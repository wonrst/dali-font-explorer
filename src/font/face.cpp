// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "face.h"
#include "profile.h"
#include "raster.h"
#include <hb-ft.h>
#include <hb-ot.h>
#include FT_MULTIPLE_MASTERS_H
#include FT_TRUETYPE_TABLES_H
#include FT_FONT_FORMATS_H
#include FT_GLYPH_H
#include FT_BBOX_H
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <unicode/ubidi.h>
#include <unicode/unistr.h>
#include <unicode/uscript.h>

namespace explorer
{
namespace
{
using std::to_string;
std::string tagName(hb_tag_t t)
{
  char s[4];
  hb_tag_to_string(t, s);
  return std::string(s, 4);
}
void check(FT_Error e, const char* step)
{
  if (e)
    throw std::runtime_error(std::string(step) + " (FreeType error " + to_string(e) + ")");
}
std::string yes(bool value)
{
  return value ? "Yes" : "No";
}
std::string box(const FT_BBox& b, double unit = 1)
{
  return number(b.xMin / unit) + ", " + number(b.yMin / unit) + "  →  " + number(b.xMax / unit) + ", " +
         number(b.yMax / unit);
}
std::string sfntName(hb_face_t* face, int id)
{
  unsigned n = hb_ot_name_get_utf8(face, id, HB_LANGUAGE_INVALID, nullptr, nullptr);
  if (!n)
    return "Unavailable";
  std::string v(n + 1, 0);
  ++n;
  hb_ot_name_get_utf8(face, id, HB_LANGUAGE_INVALID, &n, v.data());
  v.resize(n);
  return v;
}
} // namespace
Face::Face(const Font& src, int size, const std::string& axes)
{
  profile::Scope timer(profile::stats.face);
  FT_Library lib = nullptr;
  check(FT_Init_FreeType(&lib), "Init");
  library.reset(lib);
  FT_Face f = nullptr;
  check(FT_New_Face(lib, src.file.c_str(), src.index, &f), "Open face");
  handle.reset(f);
  FT_MM_Var* mm = nullptr;
  if (!FT_Get_MM_Var(f, &mm))
  {
    auto release = [lib](FT_MM_Var* v) { FT_Done_MM_Var(lib, v); };
    std::unique_ptr<FT_MM_Var, decltype(release)> mmOwner(mm, release);
    std::vector<FT_Fixed> coords(mm->num_axis);
    check(FT_Get_Var_Design_Coordinates(f, mm->num_axis, coords.data()), "Read axes");
    for (auto& s : split(axes.empty() ? src.variations : axes, ','))
    {
      hb_variation_t v{};
      if (!hb_variation_from_string(s.c_str(), -1, &v) || !std::isfinite(v.value))
        throw std::invalid_argument("Axis syntax: wght=500,wdth=95");
      unsigned i = 0;
      while (i < mm->num_axis && v.tag != mm->axis[i].tag)
        ++i;
      if (i == mm->num_axis || v.value < mm->axis[i].minimum / 65536.0 ||
          v.value > mm->axis[i].maximum / 65536.0)
        throw std::invalid_argument("Unknown or out-of-range axis: " + s);
      coords[i] = std::lround(v.value * 65536.0);
    }
    if (!axes.empty() || !src.variations.empty())
      check(FT_Set_Var_Design_Coordinates(f, mm->num_axis, coords.data()), "Set axes");
    for (unsigned i = 0; i < mm->num_axis; ++i)
    {
      const auto& a = mm->axis[i];
      axisInfo += tagName(a.tag) + "=" + number(coords[i] / 65536.) + "  [" + number(a.minimum / 65536.) +
                  " … " + number(a.maximum / 65536.) + ", default " + number(a.def / 65536.) + "]  ";
    }
  }
  else if (!axes.empty())
    throw std::invalid_argument("This face has no variable axes");
  if (!FT_IS_SCALABLE(f) && FT_HAS_FIXED_SIZES(f))
  {
    int best = 0;
    for (int i = 1; i < f->num_fixed_sizes; ++i)
      if (std::abs(f->available_sizes[i].y_ppem - size * 64) <
          std::abs(f->available_sizes[best].y_ppem - size * 64))
        best = i;
    check(FT_Select_Size(f, best), "Bitmap strike");
  }
  else
    check(FT_Set_Pixel_Sizes(f, 0, size), "Set size");
  profile::Scope hbTimer(profile::stats.hbFont);
  font.reset(hb_ft_font_create_referenced(f));
  hb_ft_font_set_load_flags(font.get(), FT_LOAD_NO_HINTING | FT_LOAD_COLOR);
}
const std::vector<std::string>& Face::tables() const
{
  if (tableList)
    return *tableList;
  auto f = get();
  std::vector<std::string> tables;
  for (FT_UInt i = 0;; ++i)
  {
    FT_ULong tag = 0, len = 0;
    if (FT_Sfnt_Table_Info(f, i, &tag, &len))
      break;
    tables.push_back(tagName(tag) + "   " + to_string(len) + " B");
  }
  tableList = std::move(tables);
  return *tableList;
}
std::vector<Cell> Face::cmap() const
{
  profile::Scope timer(profile::stats.mapping);
  std::vector<Cell> cells;
  if (FT_Select_Charmap(get(), FT_ENCODING_UNICODE))
    return cells;
  FT_UInt gid;
  for (auto c = FT_Get_First_Char(get(), &gid); gid && c <= 0x10ffff; c = FT_Get_Next_Char(get(), c, &gid))
    cells.push_back({int(c), gid});
  return cells;
}
Rows Face::details(const Font& src) const
{
  auto f = get();
  auto hb = hb_font_get_face(font.get());
  std::error_code ec;
  auto bytes = std::filesystem::file_size(src.file, ec);
  auto fmt = FT_Get_Font_Format(f);
  Rows out = {{"Family", f->family_name ? f->family_name : src.family},
              {"Subfamily", f->style_name ? f->style_name : src.style},
              {"Full name", sfntName(hb, 4)},
              {"PostScript", FT_Get_Postscript_Name(f) ? FT_Get_Postscript_Name(f) : sfntName(hb, 6)},
              {"Version", sfntName(hb, 5)},
              {"Manufacturer", sfntName(hb, 8)},
              {"Copyright", sfntName(hb, 0)},
              {"License", sfntName(hb, 13)},
              {"License URL", sfntName(hb, 14)},
              {"Format", fmt ? fmt : src.format},
              {"File", src.file},
              {"File size", ec ? "Unavailable" : to_string(bytes) + " bytes"},
              {"Face / count", to_string(src.index & 65535) + " / " + to_string(f->num_faces)},
              {"FC index", to_string(src.index)},
              {"Instance", to_string(src.index >> 16)},
              {"FC weight", src.attribute(FC_WEIGHT)},
              {"FC width", src.attribute(FC_WIDTH)},
              {"FC slant", src.attribute(FC_SLANT)},
              {"Glyphs", to_string(f->num_glyphs)},
              {"Scalable", yes(FT_IS_SCALABLE(f))},
              {"Bitmap strikes", to_string(f->num_fixed_sizes)},
              {"Fixed width", yes(FT_IS_FIXED_WIDTH(f))},
              {"Color", yes(FT_HAS_COLOR(f))},
              {"Variable", yes(FT_HAS_MULTIPLE_MASTERS(f))},
              {"Active size", to_string(pixels()) + " px"}};
  if (FT_HAS_COLOR(f))
  {
    for (auto tag : {HB_TAG('C', 'O', 'L', 'R'), HB_TAG('C', 'P', 'A', 'L')})
    {
      FT_Byte value[2];
      FT_ULong len = 2;
      if (!FT_Load_Sfnt_Table(f, tag, 0, value, &len) && len == 2)
        out.emplace_back(tagName(tag) + " version", to_string(value[0] * 256 + value[1]));
    }
    FT_Palette_Data data{};
    if (!FT_Palette_Data_Get(f, &data) && data.num_palettes)
      out.emplace_back("Palettes", to_string(data.num_palettes) + " × " + to_string(data.num_palette_entries) +
                                       " entries • default #0");
  }
  if (!axisInfo.empty())
    out.emplace_back("Axes", axisInfo);
  if (FT_IS_SCALABLE(f))
  {
    auto du = [](long v) { return to_string(v) + " du"; };
    out.insert(out.end(), {{"Units per em", to_string(f->units_per_EM)},
                           {"Ascender", du(f->ascender)},
                           {"Descender", du(f->descender)},
                           {"Height", du(f->height)},
                           {"Line gap", du(f->height - f->ascender + f->descender)},
                           {"Max advance", du(f->max_advance_width)},
                           {"Bounding box", box(f->bbox) + " du"},
                           {"Underline Y", du(f->underline_position)},
                           {"Thickness", du(f->underline_thickness)}});
  }
  out.emplace_back("FC languages", src.languages());
  auto& tables = this->tables();
  for (auto& t : tables)
    out.emplace_back(t.substr(0, 4), t.substr(7));
  if (!tables.empty())
    for (auto tag : {"cmap", "head", "hhea", "hmtx", "name", "OS/2", "GSUB", "GPOS", "GDEF", "glyf", "CFF ",
                     "CFF2", "fvar", "avar", "STAT", "COLR", "CPAL", "CBDT", "CBLC", "SVG ", "sbix"})
      if (std::none_of(tables.begin(), tables.end(), [tag](auto& t) { return t.compare(0, 4, tag) == 0; }))
        out.emplace_back(tag, "Absent");
  return out;
}
bool Face::hasSvg(unsigned gid) const
{
  auto svg = hb_ot_color_glyph_reference_svg(hb_font_get_face(font.get()), gid);
  bool present = hb_blob_get_length(svg) != 0;
  hb_blob_destroy(svg);
  return present;
}

Rows Face::glyphDetails(unsigned gid, const Image* strike) const
{
  auto f = get();
  if (gid >= unsigned(f->num_glyphs))
    throw std::invalid_argument("Invalid glyph ID");
  BaseGlyph base(f, gid);
  if (base.error)
    return {{"Glyph ID", to_string(gid)}, {"Load failed", "FreeType error " + to_string(base.error)}};
  auto slot = f->glyph;
  char glyphName[256] = {};
  bool named = FT_HAS_GLYPH_NAMES(f) && !FT_Get_Glyph_Name(f, gid, glyphName, sizeof glyphName);
  const auto m = slot->metrics;
  auto pair = [](FT_Pos x, FT_Pos y) { return number(x / 64., 5) + " × " + number(y / 64., 5) + " px"; };
  bool outline = slot->format == FT_GLYPH_FORMAT_OUTLINE && slot->outline.n_points;
  Rows out = {{"Glyph ID", to_string(gid)},
              {"Name", named ? glyphName : "Unavailable"},
              {"H / V advance", pair(m.horiAdvance, m.vertAdvance)},
              {"H bearing X/Y", pair(m.horiBearingX, m.horiBearingY)},
              {"V bearing X/Y", pair(m.vertBearingX, m.vertBearingY)},
              {"Width / height", pair(m.width, m.height)},
              {"Base outline", yes(outline)},
              {"Vertical data", FT_HAS_VERTICAL(f) ? "Font" : "FT synthesized"}};
  if (outline)
  {
    FT_BBox bounds;
    if (!FT_Outline_Get_BBox(&slot->outline, &bounds))
      out.emplace_back("Outline box", box(bounds, 64) + " px");
  }
  FT_Glyph glyph = nullptr;
  if (!FT_Get_Glyph(slot, &glyph))
  {
    FT_BBox b;
    FT_Glyph_Get_CBox(glyph, FT_GLYPH_BBOX_SUBPIXELS, &b);
    FT_Done_Glyph(glyph);
    out.emplace_back("Control box", box(b, 64) + " px");
  }
  if (FT_HAS_COLOR(f))
  {
    FT_LayerIterator it{};
    FT_UInt id, index;
    if (FT_Get_Color_Glyph_Layer(f, gid, &id, &index, &it))
      out.emplace_back("COLRv0", to_string(it.num_layers) + " layers • CPAL #0");
#ifdef HAVE_FT_COLRV1
    if (base.hasPaint)
    {
      FT_COLR_Paint p{};
      auto desc =
          compatiblePaintApi(f) && FT_Get_Paint(f, base.root, &p) && p.format == FT_COLR_PAINTFORMAT_COLR_LAYERS
              ? to_string(p.u.colr_layers.layer_iterator.num_layers) + " paint layers"
              : "Paint graph";
      out.emplace_back("COLRv1", desc + " • CPAL #0");
    }
#endif
  }
  std::optional<Image> local;
  if (!strike)
  {
    local = glyphImage(*this, gid, 64, 64, {}, true);
    strike = &*local;
  }
  if (strike->status == RasterStatus::Ready)
  {
    auto& g = *strike->inspection;
    if (strike->colr)
    {
      out.emplace_back("Renderer", "FreeType + COLRv1");
      out.emplace_back("Paint box", number(g.boxWidth) + " × " + number(g.boxHeight) + " px");
    }
    out.emplace_back("Bitmap", to_string(strike->w) + " × " + to_string(strike->h) + " px");
    out.emplace_back("Left / top", number(g.left) + " / " + number(g.top) + " px");
  }
  else
    out.emplace_back("Bitmap", strike->issue());
  return out;
}
Shape Face::shape(const std::string& text, const Params& p) const
{
  profile::Scope timer(profile::stats.shaping);
  validateUtf8(text);
  std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)> b(nullptr, hb_buffer_destroy);
  {
    profile::Scope bufferTimer(profile::stats.hbBuffer);
    b.reset(hb_buffer_create());
  }
  hb_buffer_add_utf8(b.get(), text.data(), text.size(), 0, text.size());
  hb_buffer_set_cluster_level(b.get(), static_cast<hb_buffer_cluster_level_t>(p.level));
  if (!p.language.empty())
    hb_buffer_set_language(b.get(), hb_language_from_string(p.language.c_str(), -1));
  if (!p.direction.empty())
  {
    auto dir = hb_direction_from_string(p.direction.c_str(), -1);
    if (dir == HB_DIRECTION_INVALID || fold(p.direction) != hb_direction_to_string(dir))
      throw std::invalid_argument("Direction: ltr, rtl, ttb or btt");
    hb_buffer_set_direction(b.get(), dir);
  }
  if (!p.script.empty())
  {
    auto sc = hb_script_from_string(p.script.c_str(), -1);
    if (sc == HB_SCRIPT_INVALID || p.script.size() != 4 ||
        !std::all_of(p.script.begin(), p.script.end(),
                     [](unsigned char c) { return (c >= 65 && c <= 90) || (c >= 97 && c <= 122); }))
      throw std::invalid_argument("Script must be a four-letter ISO 15924 code");
    hb_buffer_set_script(b.get(), sc);
  }
  hb_buffer_guess_segment_properties(b.get());
  std::vector<hb_feature_t> features;
  for (auto& s : split(p.features, ','))
  {
    hb_feature_t feat;
    if (!hb_feature_from_string(s.c_str(), -1, &feat))
      throw std::invalid_argument("Invalid feature: " + s);
    features.push_back(feat);
  }
  ++profile::stats.hbCalls;
  hb_shape(font.get(), b.get(), features.data(), features.size());
  if (!hb_buffer_allocation_successful(b.get()))
    throw std::runtime_error("Shaping allocation failed");
  Shape out;
  auto lang = hb_language_to_string(hb_buffer_get_language(b.get()));
  if (lang)
    out.language = lang;
  auto scriptTag = hb_script_to_iso15924_tag(hb_buffer_get_script(b.get()));
  out.script = scriptTag ? tagName(scriptTag) : "—";
  out.direction = hb_direction_to_string(hb_buffer_get_direction(b.get()));
  unsigned n;
  auto infos = hb_buffer_get_glyph_infos(b.get(), &n);
  out.glyphs.reserve(n);
  auto pos = hb_buffer_get_glyph_positions(b.get(), nullptr);
  for (unsigned i = 0; i < n; ++i)
  {
    const auto& v = pos[i];
    out.glyphs.push_back({infos[i].codepoint, infos[i].cluster, hb_glyph_info_get_glyph_flags(infos + i),
                          v.x_advance, v.y_advance, v.x_offset, v.y_offset});
    out.x += v.x_advance;
    out.y += v.y_advance;
    out.missing += infos[i].codepoint == 0;
  }
  return out;
}
} // namespace explorer

namespace explorer
{
// The raw preview orders bidi runs visually, then shapes script spans separately.
// The inspector deliberately keeps its single buffer and user-specified direction.
Shape Face::preview(const std::string& text, const Params& params) const
{
  if (text.empty())
    return {};
  const auto points = decode(text);
  // Resolve paragraph direction separately and keep clusters relative to the original UTF-8.
  Shape lines;
  size_t startByte = 0;
  auto append = [&](size_t end)
  {
    profile::checkpoint();
    auto line = preview(text.substr(startByte, end - startByte), params);
    for (auto glyph : line.glyphs)
    {
      glyph.cluster += startByte;
      lines.glyphs.push_back(glyph);
    }
    lines.x = std::max(lines.x, line.x);
    lines.missing += line.missing;
  };
  for (size_t i = 0; i < points.size(); ++i)
  {
    int c = points[i].cp;
    if (c != '\r' && c != '\n' && c != 0x85 && c != 0x2028 && c != 0x2029)
      continue;
    append(points[i].byte);
    lines.lineBreaks.push_back(lines.glyphs.size());
    if (c == '\r' && i + 1 < points.size() && points[i + 1].cp == '\n')
      ++i;
    startByte = i + 1 == points.size() ? text.size() : size_t(points[i + 1].byte);
  }
  if (!lines.lineBreaks.empty())
  {
    append(text.size());
    return lines;
  }
  auto u = icu::UnicodeString::fromUTF8(text);
  std::unique_ptr<UBiDi, decltype(&ubidi_close)> bidi(ubidi_open(), ubidi_close);
  if (!bidi)
    throw std::bad_alloc();
  UErrorCode e = U_ZERO_ERROR;
  ubidi_setPara(bidi.get(), u.getBuffer(), u.length(), UBIDI_DEFAULT_LTR, nullptr, &e);
  int n = ubidi_countRuns(bidi.get(), &e);
  if (U_FAILURE(e))
    throw std::runtime_error(u_errorName(e));
  Shape result;
  for (int run = 0; run < n; ++run)
  {
    int begin, length;
    auto dir = ubidi_getVisualRun(bidi.get(), run, &begin, &length);
    auto at = [&](int pos)
    {
      return std::lower_bound(points.begin(), points.end(), pos,
                              [](auto p, int unit) { return p.unit < unit; });
    };
    auto first = at(begin), last = at(begin + length);
    if (first == last)
      continue;
    struct Span
    {
      int start, end;
      UScriptCode script;
    };
    std::vector<Span> spans;
    int start = first->byte;
    auto sc = USCRIPT_COMMON;
    for (auto it = first; it != last; ++it)
    {
      auto script = uscript_getScript(it->cp, &e);
      if (script == USCRIPT_COMMON || script == USCRIPT_INHERITED || script == USCRIPT_UNKNOWN)
        continue;
      if (sc != USCRIPT_COMMON && sc != script)
      {
        spans.push_back({start, it->byte, sc});
        start = it->byte;
      }
      sc = script;
    }
    spans.push_back({start, last == points.end() ? int(text.size()) : last->byte, sc});
    if (dir == UBIDI_RTL)
      std::reverse(spans.begin(), spans.end());
    for (auto span : spans)
    {
      profile::checkpoint();
      auto p = params;
      p.direction = dir == UBIDI_RTL ? "rtl" : "ltr";
      p.script = uscript_getShortName(span.script);
      auto part = shape(text.substr(span.start, span.end - span.start), p);
      for (auto g : part.glyphs)
      {
        g.cluster += span.start;
        result.glyphs.push_back(g);
      }
      result.missing += part.missing;
      result.x += part.x;
      result.y += part.y;
    }
  }
  return result;
}
} // namespace explorer
