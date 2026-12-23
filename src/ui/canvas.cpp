// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "canvas.h"
#include "workspace.h"
#include <cmath>
#include <dali/public-api/adaptor-framework/canvas-renderer/canvas-renderer-shape.h>
namespace explorer
{
namespace
{
using Dali::Vector2;
using Dali::Ui::CanvasView;
using Stroke = Dali::CanvasRenderer::Shape;
Stroke makeStroke(unsigned color, float width = 1, float alpha = 1)
{
  auto shape = Stroke::New();
  shape.SetFillColor(Dali::Vector4::ZERO);
  shape.SetStrokeColor(Dali::Ui::UiColor(color, alpha).GetRgba());
  shape.SetStrokeWidth(width);
  return shape;
}
void segment(Stroke& shape, float x, float y, float u, float v)
{
  shape.AddMoveTo(Vector2{x, y});
  shape.AddLineTo(Vector2{u, v});
}
void rect(Stroke& shape, float x, float y, float w, float h)
{
  shape.AddMoveTo(Vector2{x, y});
  shape.AddLineTo(Vector2{x + w, y});
  shape.AddLineTo(Vector2{x + w, y + h});
  shape.AddLineTo(Vector2{x, y + h});
  shape.Close();
}
} // namespace
void navigation(CanvasView view, int page)
{
  view.RemoveAllDrawables();
  for (int i = 0; i < 6; ++i)
  {
    auto shape = makeStroke(i == page ? accent : dim, 1.6f);
    shape.SetStrokeCap(Stroke::StrokeCap::ROUND);
    shape.SetStrokeJoin(Stroke::StrokeJoin::ROUND);
    auto line = [&](float x, float y, float u, float v) { segment(shape, x, y, u, v); };
    auto circle = [&](float x, float y, float r) { shape.AddCircle(Vector2{x, y}, Vector2{r, r}); };
    switch (i)
    {
    case Fonts:
      line(3, 18, 9, 4);
      shape.AddLineTo(Vector2{15, 18});
      line(5.5, 13, 12.5, 13);
      line(17, 7, 17, 15);
      line(15, 7, 19, 7);
      break;
    case Fallback:
      circle(5, 5, 2);
      circle(17, 11, 2);
      circle(5, 17, 2);
      line(5, 7, 5, 15);
      line(5, 9, 8, 11);
      shape.AddLineTo(Vector2{15, 11});
      break;
    case Unicode:
      for (int j = 0; j < 4; j++)
        rect(shape, 4 + 9 * (j % 2), 4 + 9 * (j / 2), 5, 5);
      break;
    case Shaping:
      line(4, 14, 4, 8);
      line(18, 14, 18, 8);
      line(4, 11, 18, 11);
      line(7, 8, 4, 11);
      shape.AddLineTo(Vector2{7, 14});
      line(15, 8, 18, 11);
      shape.AddLineTo(Vector2{15, 14});
      line(4, 18, 18, 18);
      line(4, 4, 18, 4);
      break;
    case Configuration:
      line(8, 5, 2, 11);
      shape.AddLineTo(Vector2{8, 17});
      line(14, 5, 20, 11);
      shape.AddLineTo(Vector2{14, 17});
      line(12, 4, 10, 18);
      break;
    case Settings:
      for (int j = 0; j < 3; ++j)
      {
        int y = 5 + 6 * j, x = j == 1 ? 15 : 8;
        line(3, y, x - 2, y);
        line(x + 2, y, 19, y);
        circle(x, y, 1.9);
      }
      break;
    }

    shape.Translate(Vector2{0.f, 46.f * i});
    view.AddDrawable(shape);
  }
  view.RequestRasterization();
}

void guides(CanvasView view, const Inspection& g)
{
  view.RemoveAllDrawables();
  const float w = g.width, h = g.height, z = g.scale;
  view.SetViewBox(Vector2{w, h});
  if (g.grid)
  {
    auto grid = makeStroke(0xaab8c9, 1, .24f);
    for (float i = std::fmod(g.x, z); i < w; i += z)
      segment(grid, i + .5f, 0, i + .5f, h);
    for (float j = std::fmod(g.y, z); j < h; j += z)
      segment(grid, 0, j + .5f, w, j + .5f);
    view.AddDrawable(grid);
  }
  auto origin = makeStroke(0x57d9cf, 1, .75f);
  segment(origin, 0, g.y + .5f, w, g.y + .5f);
  segment(origin, g.x + .5f, 0, g.x + .5f, h);
  view.AddDrawable(origin);
  auto advance = makeStroke(0xff879c, 1, .75f);
  float x = g.x + g.advance * z + .5f;
  segment(advance, x, 0, x, h);
  view.AddDrawable(advance);
  auto box = makeStroke(0x859eff);
  rect(box, g.x + g.bearingX * z, g.y - g.bearingY * z, g.boxWidth * z, g.boxHeight * z);
  view.AddDrawable(box);
  if (!g.path.empty())
  {
    auto shape = makeStroke(0xfbc375, 1.25f);
    auto point = [&](FT_Vector p) { return Vector2(g.x + p.x * z / 64.f, g.y - p.y * z / 64.f); };
    Vector2 previous;
    for (const auto& part : g.path)
    {
      auto end = point(part.c);
      switch (part.count)
      {
      case 0:
        shape.AddMoveTo(end);
        break;
      case 1:
        shape.AddLineTo(end);
        break;
      case 2:
      {
        auto q = point(part.a);
        shape.AddCubicTo((previous + q * 2.f) / 3.f, (end + q * 2.f) / 3.f, end);
        break;
      }
      case 3:
        shape.AddCubicTo(point(part.a), point(part.b), end);
        break;
      }
      previous = end;
    }
    view.AddDrawable(shape);
  }
  view.RequestRasterization();
}
} // namespace explorer
