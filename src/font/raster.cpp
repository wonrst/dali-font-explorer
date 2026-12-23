// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "face.h"
#include "profile.h"
#include FT_OUTLINE_H
#include FT_BBOX_H
#include FT_COLOR_H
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

const char* Image::issue() const
{
  switch (status)
  {
  case RasterStatus::Failed:
    return "Raster failed";
  case RasterStatus::MissingSvgHooks:
    return "Missing SVG hooks";
  case RasterStatus::Monochrome:
    return "No color bitmap";
  case RasterStatus::UnsupportedPaint:
    return "Unsupported COLRv1 paint";
  case RasterStatus::Unsupported:
    return "Unsupported format";
  case RasterStatus::Empty:
    return "Empty glyph";
  default:
    return "";
  }
}
namespace
{
uint8_t mul(unsigned v, unsigned alpha)
{
  return (v * alpha + 127) / 255;
}
Rgba bgra(const uint8_t* p)
{
  return {p[2], p[1], p[0], p[3]};
}
Rgba sample(const FT_Bitmap& b, int x, int y, Rgba color)
{
  const auto* row = b.buffer + y * std::ptrdiff_t(b.pitch);
  unsigned a;
  switch (b.pixel_mode)
  {
  case FT_PIXEL_MODE_BGRA:
    // FreeType already premultiplied the color channels.
    return bgra(row + 4 * x);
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
  a = mul(a, color.a);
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

void Image::blit(const FT_Bitmap& b, double x, double y, double scale, unsigned foreground, uint8_t opacity)
{
  if (!b.width || !b.rows || scale <= 0)
    return;
  profile::Scope timer(profile::stats.bitmap);
  auto color = opaque(foreground);
  color.a = opacity;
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
  ++profile::stats.scales;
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
        // Inside a color strike the four taps have the same format.
        if (b.pixel_mode == FT_PIXEL_MODE_BGRA && unsigned(ix) < b.width - 1 && unsigned(iy) < b.rows - 1)
        {
          const auto* a = b.buffer + iy * std::ptrdiff_t(b.pitch) + ix * 4;
          auto tl = bgra(a), tr = bgra(a + 4), bl = bgra(a + b.pitch), br = bgra(a + b.pitch + 4);
          // Flat colors and transparent runs need no interpolation.
          auto src = tl == tr && tl == bl && tl == br ? tl : mix(mix(tl, tr, fx), mix(bl, br, fx), fy);
          if (src.a)
            dst = over(src, dst);
          continue;
        }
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
// The bitmap normally borrows the FreeType slot until the next load. Only
// flat COLRv1 layers need storage. Keep the base glyph's metrics in both cases.
struct Raster
{
  FT_Glyph_Metrics metrics{};
  FT_Bitmap bitmap{};
  int left = 0, top = 0;
  RasterStatus status = RasterStatus::Failed;
  std::vector<Rgba> storage;
};
#ifdef HAVE_FT_CLIP_BOX
RasterStatus solidLayers(FT_Face f, unsigned gid, FT_OpaquePaint root, FT_Color foreground, Raster& out)
{
  FT_COLR_Paint paint{};
  FT_Palette_Data data{};
  FT_Color* palette = nullptr;
  if (!FT_Get_Paint(f, root, &paint) || paint.format != FT_COLR_PAINTFORMAT_COLR_LAYERS ||
      FT_HAS_MULTIPLE_MASTERS(f))
    return RasterStatus::UnsupportedPaint;
  if (FT_Palette_Data_Get(f, &data) || FT_Palette_Select(f, 0, &palette) || !palette)
    return RasterStatus::Failed;
  auto it = paint.u.colr_layers.layer_iterator;
  if (it.num_layers > 256)
    return RasterStatus::UnsupportedPaint;
  struct Layer
  {
    unsigned id;
    FT_Color color;
  };
  std::vector<Layer> layers;
  FT_BBox bounds{};
  constexpr auto flags = FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP;
  // Accept only PaintColrLayers -> PaintGlyph -> PaintSolid. Reject the
  // whole glyph before drawing if even one layer needs a paint renderer.
  for (unsigned i = 0; i < it.num_layers; ++i)
  {
    FT_OpaquePaint op{};
    FT_COLR_Paint layer{}, fill{};
    if (!FT_Get_Paint_Layers(f, &it, &op) || !FT_Get_Paint(f, op, &layer) ||
        layer.format != FT_COLR_PAINTFORMAT_GLYPH || !FT_Get_Paint(f, layer.u.glyph.paint, &fill) ||
        fill.format != FT_COLR_PAINTFORMAT_SOLID)
      return RasterStatus::UnsupportedPaint;
    auto c = fill.u.solid.color;
    if ((c.palette_index != 0xffff && c.palette_index >= data.num_palette_entries) || c.alpha < 0 ||
        c.alpha > 16384)
      return RasterStatus::Failed;
    auto color = c.palette_index == 0xffff ? foreground : palette[c.palette_index];
    color.alpha = (color.alpha * c.alpha + 8192) / 16384;
    auto id = layer.u.glyph.glyphID;
    FT_BBox box;
    if (FT_Load_Glyph(f, id, flags) || f->glyph->format != FT_GLYPH_FORMAT_OUTLINE ||
        FT_Outline_Get_BBox(&f->glyph->outline, &box))
      return RasterStatus::Failed;
    if (!color.alpha || !f->glyph->outline.n_points)
      continue;
    if (layers.empty())
      bounds = box;
    else
    {
      bounds.xMin = std::min(bounds.xMin, box.xMin);
      bounds.yMin = std::min(bounds.yMin, box.yMin);
      bounds.xMax = std::max(bounds.xMax, box.xMax);
      bounds.yMax = std::max(bounds.yMax, box.yMax);
    }
    layers.push_back({id, color});
  }
  if (layers.empty())
    return RasterStatus::Empty;
  FT_ClipBox clip{};
  if (FT_Get_Color_Glyph_ClipBox(f, gid, &clip) &&
      (bounds.xMin < clip.bottom_left.x || bounds.yMin < clip.bottom_left.y || bounds.xMax > clip.top_right.x ||
       bounds.yMax > clip.top_right.y))
    return RasterStatus::UnsupportedPaint;
  out.left = std::floor(bounds.xMin / 64.);
  out.top = std::ceil(bounds.yMax / 64.);
  int w = int(std::ceil(bounds.xMax / 64.)) - out.left, h = out.top - int(std::floor(bounds.yMin / 64.));
  if (w <= 0 || h <= 0)
    return RasterStatus::Empty;
  if (w > 2048 || h > 2048)
    return RasterStatus::UnsupportedPaint;
  Image image(w, h, 0, true);
  for (auto [id, c] : layers)
  {
    if (FT_Load_Glyph(f, id, flags | FT_LOAD_RENDER) || f->glyph->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
      return RasterStatus::Failed;
    // Write premultiplied BGRA directly for the common FreeType sampler.
    image.blit(f->glyph->bitmap, f->glyph->bitmap_left - out.left, out.top - f->glyph->bitmap_top, 1.,
               (c.blue << 16) | (c.green << 8) | c.red, c.alpha);
  }
  out.storage = std::move(image.data);
  out.bitmap.width = w;
  out.bitmap.rows = h;
  out.bitmap.pitch = 4 * w;
  out.bitmap.pixel_mode = FT_PIXEL_MODE_BGRA;
  out.bitmap.buffer = reinterpret_cast<unsigned char*>(out.storage.data());
  return RasterStatus::Ready;
}
#endif
// Keep the FreeType 2.11 build usable with newer runtime libraries.
#if FREETYPE_MAJOR > 2 || FREETYPE_MINOR >= 12
constexpr auto missingHooks = FT_Err_Missing_SVG_Hooks;
#else
constexpr int missingHooks = 0x9e; // FT_Err_Missing_SVG_Hooks since 2.12
#endif
RasterStatus loadFailure(FT_Error error)
{
  switch (FT_ERROR_BASE(error))
  {
  case missingHooks:
    return RasterStatus::MissingSvgHooks;
  case FT_Err_Invalid_Glyph_Index:
  case FT_Err_Unimplemented_Feature:
  case FT_Err_Cannot_Render_Glyph:
  case FT_Err_Invalid_Glyph_Format:
    return RasterStatus::Unsupported;
  default:
    return RasterStatus::Failed; // Includes allocation errors. Allow retry.
  }
}
Raster load(FT_Face f, unsigned gid, unsigned fg, bool skipSvg = false)
{
  ++profile::stats.loads;
  profile::Scope timer(profile::stats.raster);
  Raster out;
  if (auto error = FT_Load_Glyph(f, gid, FT_LOAD_COLOR | FT_LOAD_NO_HINTING))
  {
    out.status = loadFailure(error);
    return out;
  }
  auto slot = f->glyph;
  out.metrics = slot->metrics;
  if (FT_HAS_COLOR(f) && slot->format == FT_GLYPH_FORMAT_OUTLINE)
  {
    FT_Color color{uint8_t(fg), uint8_t(fg >> 8), uint8_t(fg >> 16), 255};
    FT_Palette_Set_Foreground_Color(f, color);
#if FREETYPE_MAJOR > 2 || FREETYPE_MINOR >= 11
    FT_OpaquePaint root{};
    if (FT_Get_Color_Glyph_Paint(f, gid, FT_COLOR_NO_ROOT_TRANSFORM, &root))
    {
#ifdef HAVE_FT_CLIP_BOX
      out.status = solidLayers(f, gid, root, color, out);
#else
      out.status = RasterStatus::UnsupportedPaint;
#endif
      return out;
    }
#endif
  }
  if (skipSvg && slot->format == FT_MAKE_TAG('S', 'V', 'G', ' '))
  {
    out.status = RasterStatus::MissingSvgHooks;
    return out;
  }
  if (slot->format != FT_GLYPH_FORMAT_BITMAP)
  {
    if (auto error = FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL))
    {
      out.status = loadFailure(error);
      return out;
    }
  }
  auto& b = slot->bitmap;
  out.bitmap = b;
  out.left = slot->bitmap_left;
  out.top = slot->bitmap_top;
  if (!b.width || !b.rows)
    out.status = RasterStatus::Empty;
  else if (b.pixel_mode == FT_PIXEL_MODE_BGRA ||
           (b.pixel_mode >= FT_PIXEL_MODE_MONO && b.pixel_mode <= FT_PIXEL_MODE_GRAY4))
    out.status = RasterStatus::Ready;
  else
  {
    out.bitmap = {};
    out.status = RasterStatus::Unsupported;
  }
  return out;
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
      auto raster = load(f, g.id, p.fg);
      if (raster.status != RasterStatus::Ready && raster.status != RasterStatus::Empty)
        image.status = raster.status;
      image.blit(raster.bitmap, std::round(x + (raster.left + g.dx * positionScale / 64.) * scale),
                 std::round(y - (raster.top + g.dy * positionScale / 64.) * scale), scale, p.fg);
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
static Image strike(const Face& face, unsigned gid, const Raster& raster, int w, int h, const Paint& p,
                    bool inspect, int padding, bool transparent)
{
  auto f = face.get();
  auto& b = raster.bitmap;
  auto m = raster.metrics;
  double left = raster.left, top = raster.top, adv = m.horiAdvance / 64.;
  double x0 = std::min(0., left), x1 = std::max(adv, left + b.width), y0 = std::min(0., top - b.rows),
         y1 = std::max(0., top);
  double z = std::min((w - 2. * padding) / std::max(1., x1 - x0), (h - 2. * padding) / std::max(1., y1 - y0));
  z = inspect ? (z >= 1 ? floor(z) : z) : std::min(z, 1.);
  double x = round((w - z * (x0 + x1)) / 2), y = round((h + z * (y0 + y1)) / 2);
  if (!inspect)
  {
    Image image(w, h, p.bg, transparent);
    image.status = raster.status;
    image.blit(b, x + left * z, y - top * z, z, p.fg);
    return image;
  }

  // The inspector always uploads the original strike, even in enlarged mode.
  Image image(std::max(1u, b.width), std::max(1u, b.rows), p.bg, true);
  image.status = raster.status;
  image.blit(b, 0, 0, 1., p.fg);
  image.inspection =
      std::make_shared<Inspection>(Inspection{w,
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
                                              p.grid && raster.status == RasterStatus::Ready && z >= 3,
                                              {}});
  auto slot = f->glyph;
  if (p.outline && !FT_Load_Glyph(f, gid, FT_LOAD_NO_HINTING | FT_LOAD_COLOR) &&
      slot->format == FT_GLYPH_FORMAT_OUTLINE && slot->outline.n_points)
    decompose(slot->outline, *image.inspection);
  return image;
}
Image glyphImage(const Face& face, unsigned gid, int w, int h, const Paint& p, bool inspect, int padding)
{
  return strike(face, gid, load(face.get(), gid, p.fg), w, h, p, inspect, padding, false);
}
Image colorThumbnail(const Face& face, unsigned gid, int w, int h, unsigned fg, bool skipSvg)
{
  auto raster = load(face.get(), gid, fg, skipSvg);
  if (raster.status != RasterStatus::Ready || raster.bitmap.pixel_mode != FT_PIXEL_MODE_BGRA)
  {
    Image empty(1, 1, 0, true);
    empty.status = raster.status == RasterStatus::Ready ? RasterStatus::Monochrome : raster.status;
    return empty;
  }
  auto image = strike(face, gid, raster, w, h, {0, fg}, false, 1, true);
  if (std::none_of(image.data.begin(), image.data.end(), [](Rgba v) { return v.a; }))
    image.status = RasterStatus::Empty;
  return image;
}
} // namespace explorer
