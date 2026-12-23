// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "face.h"
#include "profile.h"
#include FT_OUTLINE_H
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace explorer
{
Image::Image(int width, int height, unsigned bg, bool clear) : w(width), h(height), background(bg)
{
  if (width <= 0 || height <= 0 || width > 16384 || height > 4096)
    throw std::invalid_argument("Invalid raster size");
  data.resize(size_t(width) * height, clear ? Rgba{} : opaque(bg));
}

namespace
{
uint8_t mul(unsigned v, unsigned alpha)
{
  return (v * alpha + 127) / 255;
}
Rgba sample(const FT_Bitmap& b, int x, int y, Rgba color)
{
  const auto* row = b.buffer + y * std::ptrdiff_t(b.pitch);
  unsigned a;
  switch (b.pixel_mode)
  {
  case FT_PIXEL_MODE_BGRA:
    // FreeType already premultiplied the color channels.
    row += 4 * x;
    return {row[2], row[1], row[0], row[3]};
  case FT_PIXEL_MODE_MONO:
    a = row[x / 8] & (128 >> (x % 8)) ? 255 : 0;
    break;
  case FT_PIXEL_MODE_GRAY:
    a = row[x];
    if (b.num_grays > 1 && b.num_grays < 256)
      a = a * 255 / (b.num_grays - 1);
    break;
  case FT_PIXEL_MODE_GRAY2:
    a = 85 * ((row[x / 4] >> (6 - 2 * (x % 4))) & 3);
    break;
  case FT_PIXEL_MODE_GRAY4:
    a = 17 * ((row[x / 2] >> (4 - 4 * (x % 2))) & 15);
    break;
  default:
    throw std::runtime_error("Unsupported FreeType bitmap format");
  }
  return {uint8_t(color.r * a / 255), uint8_t(color.g * a / 255), uint8_t(color.b * a / 255), uint8_t(a)};
}
Rgba over(Rgba s, Rgba d)
{
  if (s.a == 255 || !d.a)
    return s;
  unsigned a = 255 - s.a;
  return {uint8_t(s.r + mul(d.r, a)), uint8_t(s.g + mul(d.g, a)), uint8_t(s.b + mul(d.b, a)),
          uint8_t(s.a + mul(d.a, a))};
}
// Bilinear weights in 1/256 units, shared by all four premultiplied channels.
Rgba mix(Rgba a, Rgba b, int t)
{
  auto lerp = [t](int u, int v) { return uint8_t((u * (256 - t) + v * t + 128) >> 8); };
  return {lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b), lerp(a.a, b.a)};
}
} // namespace

void Image::blit(const FT_Bitmap& b, double x, double y, double scale, unsigned foreground)
{
  if (!b.width || !b.rows || scale <= 0)
    return;
  profile::Scope timer(profile::stats.bitmap);
  const auto color = opaque(foreground);
  const int left = std::max(0, int(std::floor(x))), top = std::max(0, int(std::floor(y)));
  const int right = std::min(w, int(std::ceil(x + b.width * scale)));
  const int bottom = std::min(h, int(std::ceil(y + b.rows * scale)));
  if (scale == 1. && x == int(x) && y == int(y))
  {
    for (int j = top; j < bottom; ++j)
      for (int i = left; i < right; ++i)
      {
        auto& dst = data[size_t(j) * w + i];
        dst = over(sample(b, i - int(x), j - int(y), color), dst);
      }
    return;
  }
  // Read the slot directly. Only reduced strikes and thumbnails need four taps.
  const double step = 1. / scale;
  auto tap = [&](int i, int j)
  {
    if (unsigned(i) >= b.width || unsigned(j) >= b.rows)
      return Rgba{};
    return sample(b, i, j, color);
  };
  for (int j = top; j < bottom; ++j)
  {
    double sy = (j - y + .5) * step - .5;
    int iy = std::floor(sy);
    int fy = int((sy - iy) * 256 + .5);
    for (int i = left; i < right; ++i)
    {
      auto& dst = data[size_t(j) * w + i];
      if (scale >= 1.)
        dst = over(tap(int((i - x + .5) * step), int(sy + .5)), dst);
      else
      {
        double sx = (i - x + .5) * step - .5;
        int ix = std::floor(sx);
        int fx = int((sx - ix) * 256 + .5);
        auto row = [&](int k) { return mix(tap(ix, k), tap(ix + 1, k), fx); };
        dst = over(mix(row(iy), row(iy + 1), fy), dst);
      }
    }
  }
}

namespace
{
void decompose(FT_Outline& outline, Inspection& target)
{
  // Keep numeric path data only. All DALi objects belong to the event thread.
  FT_Outline_Funcs funcs = {[](const FT_Vector* p, void* d)
                            {
                              static_cast<Inspection*>(d)->path.push_back({0, {}, {}, *p});
                              return 0;
                            },
                            [](const FT_Vector* p, void* d)
                            {
                              static_cast<Inspection*>(d)->path.push_back({1, {}, {}, *p});
                              return 0;
                            },
                            [](const FT_Vector* a, const FT_Vector* p, void* d)
                            {
                              static_cast<Inspection*>(d)->path.push_back({2, *a, {}, *p});
                              return 0;
                            },
                            [](const FT_Vector* a, const FT_Vector* b, const FT_Vector* p, void* d)
                            {
                              static_cast<Inspection*>(d)->path.push_back({3, *a, *b, *p});
                              return 0;
                            },
                            0,
                            0};
  if (FT_Outline_Decompose(&outline, &funcs, &target))
    throw std::runtime_error("Cannot decompose glyph outline");
}
constexpr unsigned aqua = 0x57d9cf, pink = 0xff879c;
void load(FT_Face f, unsigned gid)
{
  profile::Scope timer(profile::stats.raster);
  if (FT_Load_Glyph(f, gid, FT_LOAD_COLOR | FT_LOAD_NO_HINTING) ||
      FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL))
    throw std::runtime_error("Cannot rasterize glyph " + std::to_string(gid));
}
} // namespace
double previewScale(const Face& face, int height, int targetPixels)
{
  auto m = face.get()->size->metrics;
  double natural = targetPixels > 0 ? double(targetPixels) / std::max(1, face.pixels()) : 1.;
  return std::min(natural, (height - 8.) / std::max(1., (m.ascender - m.descender) / 64.));
}
Image render(const Face& face, const Shape& shape, int w, int h, const Paint& p, int targetPixels,
             double positionScale, int inset)
{
  Image image(w, h, p.bg, p.baseline || p.metrics);
  auto f = face.get();
  auto m = f->size->metrics;
  double asc = m.ascender / 64., desc = m.descender / 64.;
  double scale = previewScale(face, h, targetPixels);
  double pitch = std::max(1., std::round((asc - desc) * scale));
  double firstY = std::round((h + (asc + desc) * scale) / 2);
  if (!shape.lineBreaks.empty())
    firstY = std::max(std::round(asc * scale), firstY - std::round(shape.lineBreaks.size() * pitch / 2));
  size_t start = 0;
  for (size_t line = 0; line <= shape.lineBreaks.size(); ++line)
  {
    double x = inset, y = firstY + line * pitch;
    if (y - asc * scale >= h)
      break;
    if (shape.y)
    {
      x = w * .5;
      y = shape.y < 0 ? 5 : h - 5;
    }
    auto guide = [&](double pos, unsigned color)
    { image.bands.push_back({0, float(std::round(pos)), float(w), 1, color, true}); };
    if (p.metrics)
      for (auto v : {asc, desc})
        guide(y - v * scale, 0x899ee6);
    if (p.baseline)
      guide(y, aqua);
    size_t end = line < shape.lineBreaks.size() ? shape.lineBreaks[line] : shape.glyphs.size();
    for (size_t i = start; i < end; ++i)
    {
      const auto& g = shape.glyphs[i];
      if (x > w + 2 * face.pixels() || y > h + 2 * face.pixels() || y < -2 * face.pixels())
        break;
      load(f, g.id);
      auto slot = f->glyph;
      image.blit(slot->bitmap, std::round(x + (slot->bitmap_left + g.dx * positionScale / 64.) * scale),
                 std::round(y - (slot->bitmap_top + g.dy * positionScale / 64.) * scale), scale, p.fg);
      if (!g.id)
        image.bands.push_back(
            {float(x), float(y + 2), float(std::max(4., g.ax * positionScale / 64. * scale)), 1, pink});
      x += g.ax * positionScale / 64. * scale;
      y -= g.ay * positionScale / 64. * scale;
    }
    start = end;
  }
  return image;
}
Image glyphImage(const Face& face, unsigned gid, int w, int h, const Paint& p, bool inspect)
{
  auto f = face.get();
  load(f, gid);
  auto slot = f->glyph;
  auto& b = slot->bitmap;
  auto m = slot->metrics;
  double left = slot->bitmap_left, top = slot->bitmap_top, adv = m.horiAdvance / 64.;
  double x0 = std::min(0., left), x1 = std::max(adv, left + b.width), y0 = std::min(0., top - b.rows),
         y1 = std::max(0., top);
  double z = std::min((w - 12.) / std::max(1., x1 - x0), (h - 12.) / std::max(1., y1 - y0));
  z = inspect ? (z >= 1 ? floor(z) : z) : std::min(z, 1.);
  double x = round((w - z * (x0 + x1)) / 2), y = round((h + z * (y0 + y1)) / 2);
  if (!inspect)
  {
    Image image(w, h, p.bg);
    image.blit(b, x + left * z, y - top * z, z, p.fg);
    return image;
  }

  // The inspector always uploads the original strike, even in enlarged mode.
  Image image(std::max(1u, b.width), std::max(1u, b.rows), p.bg, true);
  image.blit(b, 0, 0, 1., p.fg);
  image.inspection = std::make_shared<Inspection>(Inspection{w,
                                                             h,
                                                             float(x),
                                                             float(y),
                                                             float(z),
                                                             float(left),
                                                             float(top),
                                                             float(adv),
                                                             m.horiBearingX / 64.f,
                                                             m.horiBearingY / 64.f,
                                                             m.width / 64.f,
                                                             m.height / 64.f,
                                                             p.grid && z >= 3,
                                                             {}});
  if (p.outline && !FT_Load_Glyph(f, gid, FT_LOAD_NO_HINTING | FT_LOAD_COLOR) &&
      slot->format == FT_GLYPH_FORMAT_OUTLINE)
    decompose(slot->outline, *image.inspection);
  return image;
}
} // namespace explorer
