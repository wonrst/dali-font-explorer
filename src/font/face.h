// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "catalog.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
namespace explorer
{
struct Params
{
  std::string language, script, direction, features, axes;
  int pixels = 34, level = 0;
  // File, face index, ppem and axes belong to the active Face.
  std::string shapeKey() const
  {
    return language + '\0' + script + '\0' + direction + '\0' + features + '\0' + std::to_string(level);
  }
};
struct Glyph
{
  unsigned id, cluster, flags;
  int ax, ay, dx, dy;
};
struct Shape
{
  std::vector<Glyph> glyphs;
  // Explicit line boundaries in the raw preview. Shaping Inspector uses a single run.
  std::vector<size_t> lineBreaks;
  int64_t x = 0, y = 0;
  int missing = 0;
  std::string script, language, direction;
};
// Bytes are in DALi RGBA8888 order. Color channels are premultiplied.
struct Rgba
{
  uint8_t r, g, b, a;
  bool operator==(Rgba v) const { return r == v.r && g == v.g && b == v.b && a == v.a; }
  bool operator!=(Rgba v) const { return !(*this == v); }
};
static_assert(sizeof(Rgba) == 4);
inline Rgba opaque(unsigned rgb)
{
  return {uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb), 255};
}
struct Band
{
  float x, y, w, h;
  unsigned color;
  bool behind = false;
  bool operator==(const Band& b) const
  {
    return x == b.x && y == b.y && w == b.w && h == b.h && color == b.color && behind == b.behind;
  }
};
struct Inspection
{
  int width, height;
  float x, y, scale, left, top, advance;
  float bearingX, bearingY, boxWidth, boxHeight;
  bool grid;
  // FreeType move, line, quadratic and cubic commands, in 26.6 pixel units.
  struct Segment
  {
    int count;
    FT_Vector a, b, c;
  };
  std::vector<Segment> path;
};
enum class RasterStatus
{
  Ready,
  Empty,
  Unsupported,
  Failed,
  UnsupportedPaint,
  OutOfMemory,
  MissingSvgHooks,
  Monochrome
};
struct GlyphRaster
{
  RasterStatus status;
  bool color, colr;
  // Non-transparent pixels relative to the glyph origin, before preview scaling (Y down).
  int left = 0, top = 0, width = 0, height = 0;
};
struct Image
{
  int w, h;
  unsigned background;
  std::vector<Rgba> data;
  std::vector<Band> bands;
  std::shared_ptr<Inspection> inspection;
  RasterStatus status = RasterStatus::Ready;
  bool colr = false;
  bool retryable() const { return status == RasterStatus::Failed || status == RasterStatus::OutOfMemory; }
  const char* issue() const;
  Image(int w, int h, unsigned color, bool clear = false);
  void blit(const FT_Bitmap& bitmap, double x, double y, double scale, unsigned foreground);
};
struct Cell
{
  int cp;
  unsigned gid;
};
class Face
{
  std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> library{nullptr, FT_Done_FreeType};
  std::unique_ptr<FT_FaceRec_, decltype(&FT_Done_Face)> handle{nullptr, FT_Done_Face};
  std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> font{nullptr, hb_font_destroy};

public:
  Face(const Font&, int pixels, const std::string& axes = {});
  FT_Face get() const { return handle.get(); }
  int pixels() const { return get()->size->metrics.y_ppem; }
  std::vector<Cell> cmap() const;
  Rows details(const Font&) const;
  Rows glyphDetails(unsigned gid, const Image* strike = nullptr) const;
  bool hasSvg(unsigned gid) const;
  Shape preview(const std::string&, const Params&) const;
  Shape shape(const std::string&, const Params&) const;
  std::string axisInfo;
  const std::vector<std::string>& tables() const;

private:
  mutable std::optional<std::vector<std::string>> tableList;
};
struct Paint
{
  uint32_t bg = 0xffffff, fg = 0x202b41;
  bool baseline = false, metrics = false, grid = false, outline = false, transparent = false;
};
double previewScale(const Face& face, int height, int targetPixels = 0);
Image render(const Face&, const Shape&, int width, int height, const Paint&, int targetPixels = 0,
             double positionScale = 1, int inset = 12, std::vector<GlyphRaster>* output = nullptr);
Image glyphImage(const Face&, unsigned gid, int width, int height, const Paint&, bool inspect = false,
                 int padding = 6);
// Transparent premultiplied color only. An outline fallback is not a color thumbnail.
Image colorThumbnail(const Face&, unsigned gid, int w, int h, unsigned fg, bool skipSvg);
} // namespace explorer
