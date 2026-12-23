// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "profile.h"
#include "raster.h"
#include FT_OUTLINE_H
#include <algorithm>
#include <climits>
#include <cmath>

namespace explorer
{
namespace
{
constexpr auto unsupported = RasterStatus::UnsupportedPaint;
constexpr unsigned maxDepth = 48, maxNodes = 16384, maxStops = 256;
constexpr int maxDimension = 2048, maxCoordinate = 32768; // pixels

void check(FT_Error error)
{
  if (error)
    throw FT_ERROR_BASE(error) == FT_Err_Out_Of_Memory ? RasterStatus::OutOfMemory : RasterStatus::Failed;
}

double fixed(FT_Fixed v)
{
  return v / 65536.;
}
struct Point
{
  double x, y;
  Point operator-(Point p) const { return {x - p.x, y - p.y}; }
  double dot(Point p) const { return x * p.x + y * p.y; }
};
Point point(FT_Vector p)
{
  return {fixed(p.x), fixed(p.y)};
}

// Map design units to pixels (y up). A transform below PaintGlyph affects
// the brush only. The outline has already been rasterized in its own space.
struct Transform
{
  double xx, xy, dx, yx, yy, dy;
  Point map(double x, double y) const { return {xx * x + xy * y + dx, yx * x + yy * y + dy}; }
  Transform operator*(Transform b) const
  {
    auto p = map(b.dx, b.dy);
    return {xx * b.xx + xy * b.yx, xx * b.xy + xy * b.yy, p.x,
            yx * b.xx + yy * b.yx, yx * b.xy + yy * b.yy, p.y};
  }
  Transform inverse() const
  {
    double d = xx * yy - xy * yx;
    if (!std::isfinite(d) || std::abs(d) < 1e-15)
      throw unsupported;
    return {yy / d, -xy / d, (xy * dy - yy * dx) / d, -yx / d, xx / d, (yx * dx - xx * dy) / d};
  }
};

// COLR interpolation and blending use premultiplied, linear-light sRGB.
// Convert to the app's premultiplied byte format only once, after compositing.
struct Color
{
  float r, g, b, a;
  Color operator*(float k) const { return {r * k, g * k, b * k, a * k}; }
  Color operator+(Color c) const { return {r + c.r, g + c.g, b + c.b, a + c.a}; }
  Color over(Color dst) const { return *this + dst * (1 - a); }
  FT_Color bgra() const
  {
    if (!a)
      return {};
    auto channel = [this](float v)
    {
      float x = std::clamp(v / a, 0.f, 1.f);
      float y = x <= .0031308f ? 12.92f * x : 1.055f * std::pow(x, 1 / 2.4f) - .055f;
      return uint8_t(std::lround(255 * a * y));
    };
    return {channel(b), channel(g), channel(r), uint8_t(std::lround(255 * a))};
  }
};

Color composite(Color src, Color dst, FT_Composite_Mode mode)
{
  if (mode == FT_COLR_COMPOSITE_SRC_IN)
    return src * dst.a;
  if (mode == FT_COLR_COMPOSITE_SRC_OVER || !src.a || !dst.a)
    return src.over(dst);
  // W3C soft light operates on unassociated components in the overlap.
  auto soft = [&](float s, float d)
  {
    s /= src.a;
    d /= dst.a;
    float f = d <= .25f ? ((16 * d - 12) * d + 4) * d : std::sqrt(d);
    return d + (2 * s - 1) * (s <= .5f ? d * (1 - d) : f - d);
  };
  Color blend{soft(src.r, dst.r), soft(src.g, dst.g), soft(src.b, dst.b), 1};
  return src * (1 - dst.a) + dst * (1 - src.a) + blend * (src.a * dst.a);
}

struct Stop
{
  double offset;
  Color color;
};
struct Gradient
{
  std::vector<Stop> stops;
  Point origin{}, delta{};
  double radius = 0, dr = 0, quadratic = 0;
  bool radial = false;

  Color sample(Point pixel) const
  {
    Point p = pixel - origin;
    double t = p.dot(delta);
    if (radial)
    {
      // |p - t*delta|² = (radius + t*dr)². Use the last positive-radius circle.
      double b = t + radius * dr, c = p.dot(p) - radius * radius;
      double disc = b * b - quadratic * c;
      if (disc < 0 || (!quadratic && !b))
        return {};
      if (!quadratic)
        t = c / (2 * b);
      else
      {
        double span = std::sqrt(disc) / std::abs(quadratic);
        t = b / quadratic + span;
        if (radius + t * dr <= 0)
          t -= 2 * span;
      }
      if (radius + t * dr <= 0)
        return {};
    }
    if (!std::isfinite(t))
      throw unsupported;
    auto next =
        std::upper_bound(stops.begin(), stops.end(), t, [](double v, const Stop& s) { return v < s.offset; });
    if (next == stops.begin())
      return next->color;
    auto& prev = next[-1];
    if (next == stops.end())
      return prev.color;
    float k = (t - prev.offset) / (next->offset - prev.offset);
    return prev.color * (1 - k) + next->color * k;
  }
};

using Pixels = std::vector<Color>;
struct GlyphPaint
{
  FT_Face face;
  FT_Color foreground;
  FT_Color* palette = nullptr;
  FT_Palette_Data info{};
  int left = 0, top = 0, width = 0, height = 0;
  unsigned nodes = 0;
  // Bound work across the entire graph, including repeated references.
  int64_t remainingSamples = 32 * 1024 * 1024;      // masks and unmasked fills
  int64_t remainingSurfacePixels = 2 * 1024 * 1024; // canvas and composite pairs
  FT_BBox bounds{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};

  Color color(FT_ColorIndex i) const
  {
    if (i.palette_index != 0xffff && i.palette_index >= info.num_palette_entries)
      throw unsupported;
    FT_Color c = i.palette_index == 0xffff ? foreground : palette[i.palette_index];
    auto linear = [](uint8_t channel)
    {
      float x = channel / 255.f;
      return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
    };
    float a = c.alpha / 255.f * std::clamp(i.alpha / 16384.f, 0.f, 1.f);
    return {linear(c.red) * a, linear(c.green) * a, linear(c.blue) * a, a};
  }
  Gradient gradient(const FT_COLR_Paint& paint) const
  {
    Gradient g;
    bool linear = paint.format == FT_COLR_PAINTFORMAT_LINEAR_GRADIENT;
    auto& line = linear ? paint.u.linear_gradient.colorline : paint.u.radial_gradient.colorline;
    auto it = line.color_stop_iterator;
    if (line.extend != FT_COLR_PAINT_EXTEND_PAD || !it.num_color_stops || it.num_color_stops > maxStops)
      throw unsupported;
    if (linear)
    {
      auto& l = paint.u.linear_gradient;
      g.origin = point(l.p0);
      auto u = point(l.p1) - g.origin, v = point(l.p2) - g.origin;
      double d = u.x * v.y - u.y * v.x;
      // OpenType COLR specifies no paint for coincident/parallel
      // projection points or two identical radial circles.
      if (!d)
        return {};
      g.delta = {v.y / d, -v.x / d};
    }
    else
    {
      auto& r = paint.u.radial_gradient;
      g.radial = true;
      g.origin = point(r.c0);
      g.delta = point(r.c1) - g.origin;
      g.radius = fixed(r.r0);
      g.dr = fixed(r.r1) - g.radius;
      g.quadratic = g.delta.dot(g.delta) - g.dr * g.dr;
      if (!g.quadratic && !g.dr)
        return {};
    }
    // Experimental FreeType headers used F2Dot14 before the stable 16.16 API.
    constexpr double unit = fixedStopOffsets ? 65536. : 16384.;
    g.stops.reserve(it.num_color_stops);
    for (unsigned i = 0; i < it.num_color_stops; ++i)
    {
      FT_ColorStop stop{};
      if (!FT_Get_Colorline_Stops(face, &stop, &it))
        throw unsupported;
      g.stops.push_back({stop.stop_offset / unit, color(stop.color)});
    }
    std::stable_sort(g.stops.begin(), g.stops.end(),
                     [](const Stop& a, const Stop& b) { return a.offset < b.offset; });
    return g;
  }

  void outline(unsigned gid, Transform t, bool measure)
  {
    check(FT_Load_Glyph(face, gid, FT_LOAD_NO_SCALE));
    auto slot = face->glyph;
    if (slot->format != FT_GLYPH_FORMAT_OUTLINE)
      throw unsupported;
    auto& shape = slot->outline;
    for (int i = 0; i < shape.n_points; ++i)
    {
      auto& p = shape.points[i];
      auto v = t.map(p.x, p.y);
      if (!(std::abs(v.x) <= maxCoordinate && std::abs(v.y) <= maxCoordinate))
        throw unsupported;
      p = {std::lround(v.x * 64), std::lround(v.y * 64)};
    }
    FT_BBox b;
    FT_Outline_Get_CBox(&shape, &b);
    if (measure)
    {
      bounds = {std::min(bounds.xMin, b.xMin), std::min(bounds.yMin, b.yMin), std::max(bounds.xMax, b.xMax),
                std::max(bounds.yMax, b.yMax)};
      return;
    }
    auto w = b.xMax - b.xMin, h = b.yMax - b.yMin;
    if (w > maxDimension * 64 || h > maxDimension * 64)
      throw unsupported;
    // Allow for fractional coverage at both ends before FreeType allocates the mask.
    remainingSamples -= (w / 64 + 2) * (h / 64 + 2);
    if (remainingSamples < 0)
      throw unsupported;
    check(FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL));
    if (slot->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
      throw unsupported;
  }

  void fill(Pixels& dst, FT_GlyphSlot mask, Transform t, const FT_COLR_Paint& paint)
  {
    bool solid = paint.format == FT_COLR_PAINTFORMAT_SOLID;
    Color c{};
    Gradient g;
    if (solid)
      c = color(paint.u.solid.color);
    else
    {
      g = gradient(paint);
      if (g.stops.empty())
        return;
      t = t.inverse();
    }
    int x0 = mask ? mask->bitmap_left - left : 0, y0 = mask ? top - mask->bitmap_top : 0;
    int x1 = mask ? std::min(width, x0 + int(mask->bitmap.width)) : width;
    int y1 = mask ? std::min(height, y0 + int(mask->bitmap.rows)) : height;
    if (!mask && (remainingSamples -= width * height) < 0)
      throw unsupported;
    for (int y = std::max(0, y0); y < y1; ++y)
    {
      for (int x = std::max(0, x0); x < x1; ++x)
      {
        int a = mask ? mask->bitmap.buffer[(y - y0) * mask->bitmap.pitch + x - x0] : 255;
        if (!a)
          continue;
        if (!solid)
          c = g.sample(t.map(left + x + .5, top - y - .5));
        auto& d = dst[y * width + x];
        d = (c * (a / 255.f)).over(d);
      }
    }
  }

  // A null destination collects bounds for fonts without a ClipBox.
  // While a glyph mask is borrowed, only brush transforms and fills may follow.
  void draw(FT_OpaquePaint ref, Transform t, Pixels* dst, unsigned depth = 0, FT_GlyphSlot mask = nullptr)
  {
    if (depth >= maxDepth || ++nodes > maxNodes)
      throw unsupported;
    if (nodes % 64 == 0)
      profile::checkpoint();
    FT_COLR_Paint paint{};
    if (!FT_Get_Paint(face, ref, &paint))
      throw unsupported;
    auto& u = paint.u;
    switch (paint.format)
    {
    case FT_COLR_PAINTFORMAT_TRANSFORM:
    {
      auto& m = u.transform.affine;
      return draw(u.transform.paint,
                  t * Transform{fixed(m.xx), fixed(m.xy), fixed(m.dx), fixed(m.yx), fixed(m.yy), fixed(m.dy)},
                  dst, depth + 1, mask);
    }
    case FT_COLR_PAINTFORMAT_TRANSLATE:
      return draw(u.translate.paint, t * Transform{1, 0, fixed(u.translate.dx), 0, 1, fixed(u.translate.dy)},
                  dst, depth + 1, mask);
    case FT_COLR_PAINTFORMAT_SCALE:
    {
      auto& s = u.scale;
      double x = fixed(s.scale_x), y = fixed(s.scale_y);
      return draw(s.paint, t * Transform{x, 0, (1 - x) * fixed(s.center_x), 0, y, (1 - y) * fixed(s.center_y)},
                  dst, depth + 1, mask);
    }
    case FT_COLR_PAINTFORMAT_SOLID:
    case FT_COLR_PAINTFORMAT_LINEAR_GRADIENT:
    case FT_COLR_PAINTFORMAT_RADIAL_GRADIENT:
      if (!dst)
        throw unsupported; // An unbounded fill without a clip.
      return fill(*dst, mask, t, paint);
    default:
      break;
    }
    if (mask)
      throw unsupported;

    switch (paint.format)
    {
    case FT_COLR_PAINTFORMAT_GLYPH:
      outline(u.glyph.glyphID, t, !dst);
      if (dst)
        draw(u.glyph.paint, t, dst, depth + 1, face->glyph);
      return;
    case FT_COLR_PAINTFORMAT_COLR_LAYERS:
    {
      auto it = u.colr_layers.layer_iterator;
      for (unsigned i = 0; i < it.num_layers; ++i)
      {
        FT_OpaquePaint child{};
        if (!FT_Get_Paint_Layers(face, &it, &child))
          throw unsupported;
        draw(child, t, dst, depth + 1);
      }
      return;
    }
    case FT_COLR_PAINTFORMAT_COLR_GLYPH:
    {
      FT_OpaquePaint child{};
      if (!FT_Get_Color_Glyph_Paint(face, u.colr_glyph.glyphID, FT_COLOR_NO_ROOT_TRANSFORM, &child))
        throw unsupported;
      return draw(child, t, dst, depth + 1);
    }
    case FT_COLR_PAINTFORMAT_COMPOSITE:
      return drawComposite(u.composite, t, dst, depth + 1);
    default:
      throw unsupported;
    }
  }

  void drawComposite(const FT_PaintComposite& c, Transform t, Pixels* dst, unsigned depth)
  {
    auto mode = c.composite_mode;
    if (mode != FT_COLR_COMPOSITE_SRC_IN && mode != FT_COLR_COMPOSITE_SOFT_LIGHT &&
        mode != FT_COLR_COMPOSITE_SRC_OVER)
      throw unsupported;
    if (!dst)
    {
      draw(c.backdrop_paint, t, nullptr, depth);
      return draw(c.source_paint, t, nullptr, depth);
    }
    if ((remainingSurfacePixels -= 2 * width * height) < 0)
      throw unsupported;
    Pixels back(dst->size()), src(dst->size());
    draw(c.backdrop_paint, t, &back, depth);
    draw(c.source_paint, t, &src, depth);
    for (size_t i = 0; i < src.size(); ++i)
      (*dst)[i] = composite(src[i], back[i], mode).over((*dst)[i]);
  }

  RasterStatus render(unsigned gid, FT_OpaquePaint root, Raster& out)
  {
    auto& m = face->size->metrics;
    Transform t{fixed(m.x_scale) / 64, 0, 0, 0, fixed(m.y_scale) / 64, 0};
    FT_ClipBox box{};
    bool clipped = FT_Get_Color_Glyph_ClipBox(face, gid, &box);
    if (clipped)
      bounds = {box.bottom_left.x, box.bottom_left.y, box.top_right.x, box.top_right.y};
    else
      draw(root, t, nullptr);
    if (bounds.xMin >= bounds.xMax || bounds.yMin >= bounds.yMax)
      return RasterStatus::Empty;
    if (bounds.xMin < -maxCoordinate * 64 || bounds.yMin < -maxCoordinate * 64 ||
        bounds.xMax > maxCoordinate * 64 || bounds.yMax > maxCoordinate * 64)
      throw unsupported;
    left = std::floor(bounds.xMin / 64.);
    top = std::ceil(bounds.yMax / 64.);
    width = std::ceil(bounds.xMax / 64.) - left;
    height = top - std::floor(bounds.yMin / 64.);
    if (width > maxDimension || height > maxDimension || (remainingSurfacePixels -= width * height) < 0)
      throw unsupported;

    check(FT_Palette_Data_Get(face, &info));
    check(FT_Palette_Select(face, 0, &palette));
    Pixels pixels(width * height);
    draw(root, t, &pixels);
    return storeBitmap(pixels, clipped, out);
  }

  RasterStatus storeBitmap(Pixels& pixels, bool clipped, Raster& out) const
  {
    // Tighten the strike to visible ink, preserving its position relative to the baseline.
    int x0 = width, y0 = height, x1 = 0, y1 = 0;
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
      {
        auto& p = pixels[y * width + x];
        if (clipped && (!x || !y || x == width - 1 || y == height - 1))
        {
          // The clip is in 26.6 pixels, including fractional edge coverage.
          FT_Pos px = (left + x) * 64, py = (top - y - 1) * 64;
          auto dx = std::min(px + 64, bounds.xMax) - std::max(px, bounds.xMin);
          auto dy = std::min(py + 64, bounds.yMax) - std::max(py, bounds.yMin);
          p = p * (dx * dy / 4096.f);
        }
        if (p.a < .5f / 255)
          continue;
        x0 = std::min(x0, x);
        y0 = std::min(y0, y);
        x1 = std::max(x1, x + 1);
        y1 = std::max(y1, y + 1);
      }
    if (x0 >= x1)
      return RasterStatus::Empty;
    out.allocateColr(left + x0, top - y0, x1 - x0, y1 - y0);
    auto dest = out.colrPixels.get();
    for (int y = y0; y < y1; ++y)
      for (int x = x0; x < x1; ++x)
        *dest++ = pixels[y * width + x].bgra();
    return RasterStatus::Ready;
  }
};
} // namespace

RasterStatus renderColr(FT_Face face, unsigned gid, FT_OpaquePaint root, FT_Color foreground, Raster& out)
try
{
  return GlyphPaint{face, foreground}.render(gid, root, out);
}
catch (RasterStatus status)
{
  return status;
}
catch (const std::bad_alloc&)
{
  return RasterStatus::OutOfMemory;
}
} // namespace explorer
