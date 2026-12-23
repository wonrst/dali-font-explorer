// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "workspace.h"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <unicode/uchar.h>

namespace explorer
{
const char* statusName(SequenceStatus status)
{
  constexpr const char* names[] = {"Single glyph", "Multiple glyphs", "Missing", "Indeterminate"};
  return names[int(status)];
}

SequenceStatus sequenceStatus(const Shape& shape, const string& text)
{
  // Keep the actual HB run intact. A hidden space or zero-width .notdef in
  // a run with default ignorables is not evidence of a missing component.
  int advancing = 0;
  for (auto& g : shape.glyphs)
    if (g.ax || g.ay)
    {
      if (!g.id)
        return SequenceStatus::Missing;
      ++advancing;
    }
  if (shape.missing || (advancing == 1 && shape.glyphs.size() > 1))
    for (auto p : decode(text))
      if (u_hasBinaryProperty(p.cp, UCHAR_DEFAULT_IGNORABLE_CODE_POINT))
        return SequenceStatus::Indeterminate;
  if (shape.missing)
    return SequenceStatus::Missing;
  if (!advancing)
    return SequenceStatus::Indeterminate;
  return shape.glyphs.size() == 1 ? SequenceStatus::Single : SequenceStatus::Multiple;
}

void SequenceScan::analyze(Face& face, const Params& params)
{
  // Publish together so cancellation cannot mix faces. Keep no bitmaps or runs here.
  SequenceScan next;
  next.key = params.shapeKey();
  next.results.reserve(emojiCount());
  next.singleGids.resize(emojiCount());
  for (int i = 0; i < emojiCount(); ++i)
  {
    if (!(i % 32))
      profile::checkpoint();
    auto e = emojiAt(i);
    string text = e.text;
    auto shape = face.shape(text, params);
    auto status = sequenceStatus(shape, text);
    next.results.push_back(status);
    if (e.qualified())
    {
      ++next.versions[e.version][int(status)];
      if (status == SequenceStatus::Single)
        next.singleGids[i] = shape.glyphs.front().id;
    }
  }
  *this = std::move(next);
}

namespace
{
Image rawImage(Face& face, const Shape& shape, int w, int h, unsigned color,
               std::vector<GlyphRaster>* output = nullptr)
{
  double length = std::abs(shape.x / 64.);
  double fit = (w - 6) / std::max(1., length);
  int target = std::max(1, int(std::min(double(h), face.pixels() * fit)));
  int left = std::max(1, int((w - shape.x / 64. * previewScale(face, h, target)) / 2));
  return render(face, shape, w, h, {panel, color, output != nullptr, false, false, false, true}, target, 1,
                left, output);
}

// Equal thumbnails can hide clipping and downsampling. Check the unscaled
// strikes at the selected ppem only when two different GIDs look identical.
bool sameStrike(Face& face, unsigned a, unsigned b, int w, int h, unsigned color)
{
  if (a == b)
    return true;
  const auto first = glyphImage(face, a, w, h, {panel, color}, true);
  const auto second = glyphImage(face, b, w, h, {panel, color}, true);
  return first.status == RasterStatus::Ready && second.status == RasterStatus::Ready && first.w == second.w &&
         first.h == second.h && first.data == second.data;
}

bool samePosition(const Glyph& a, const Glyph& b)
{
  return std::tie(a.id, a.ax, a.ay, a.dx, a.dy) == std::tie(b.id, b.ax, b.ay, b.dx, b.dy);
}

// Retain selectors and modifiers in each ZWJ part. Avoid inferring boundaries
// for arbitrary custom text or splitting tag characters into standalone runs.
std::vector<string> parts(const string& text, const std::vector<Point>& points)
{
  std::vector<string> out;
  size_t begin = 0;
  for (size_t i = 0; i < points.size(); ++i)
    if (points[i].cp == 0x200d)
    {
      if (size_t(points[i].byte) == begin || i + 1 == points.size())
        return {};
      out.push_back(text.substr(begin, points[i].byte - begin));
      begin = points[i + 1].byte;
    }
  if (begin)
  {
    out.push_back(text.substr(begin));
  }
  else if (points.size() >= 2)
  {
    auto last = points.back();
    auto regional = [](int cp) { return cp >= 0x1f1e6 && cp <= 0x1f1ff; };
    if (last.cp == 0xe007f && points.size() > 2 &&
        std::all_of(points.begin() + 1, points.end() - 1,
                    [](Point p) { return p.cp >= 0xe0020 && p.cp < 0xe007f; }))
      return {utf8(points.front().cp)};
    if ((points.size() == 2 && regional(points.front().cp) && regional(last.cp)) ||
        ((points.size() == 2 || (points.size() == 3 && points[1].cp == 0xfe0f)) &&
         ((last.cp >= 0x1f3fb && last.cp <= 0x1f3ff) || last.cp == 0x20e3)))
      return {text.substr(0, last.byte), text.substr(last.byte)};
  }
  return out;
}
} // namespace

Image sequenceTile(Face& face, const Params& params, const string& text, unsigned color)
{
  auto shape = face.shape(text, params);
  auto image = rawImage(face, shape, EmojiThumbnails::width, EmojiThumbnails::height, color);
  if (image.status == RasterStatus::Ready &&
      std::none_of(image.data.begin(), image.data.end(), [](Rgba c) { return c.a; }))
    image.status = RasterStatus::Empty;
  return image;
}

void SequenceScan::preview(Preview& p, Face& face, const Params& params, int w, int h,
                           const std::vector<Point>* compare) const
{
  p.shape = face.shape(p.text, params);
  p.image = std::make_shared<Image>(rawImage(face, p.shape, w, h, foreground, &p.raster));
  if (!compare)
    return;
  const auto& points = *compare;
  const auto& glyphs = p.shape.glyphs;
  if (p.shape.missing)
  {
    for (auto point : points)
      if (!u_hasBinaryProperty(point.cp, UCHAR_DEFAULT_IGNORABLE_CODE_POINT) &&
          !FT_Get_Char_Index(face.get(), point.cp))
      {
        p.observation = "No base cmap entry · " + code(point.cp);
        break;
      }
    return;
  }
  if (glyphs.size() == 1 && glyphs.front().id)
  {
    int count = std::count(singleGids.begin(), singleGids.end(), glyphs.front().id);
    if (count >= 2)
    {
      int shown = 0;
      for (size_t i = 0; i < singleGids.size(); ++i)
        if (singleGids[i] == glyphs.front().id)
        {
          if (shown)
            p.evidence += " / ";
          p.evidence += emojiAt(i).name;
          if (++shown == 3)
            break;
        }
      p.observation = "Shared GID · " + to_string(count) + " fully-qualified inputs";
      p.evidence += count > 3 ? " / …" : "";
      return;
    }
  }
  if (glyphs.size() != p.raster.size() || points.size() < 2)
    return;

  auto inputs = parts(p.text, points);
  if (inputs.empty())
    return;
  std::vector<Glyph> visible;
  int64_t pen = 0, right = 0;
  bool separate = true;
  for (size_t i = 0; i < glyphs.size(); ++i)
  {
    const auto& g = glyphs[i];
    const auto& ink = p.raster[i];
    if (ink.status == RasterStatus::Empty && !g.ax && !g.ay)
      continue;
    if (ink.status != RasterStatus::Ready)
      return;
    int64_t left = pen + g.dx + 64LL * ink.left;
    separate &= g.ax > 0 && !g.ay && (visible.empty() || left >= right);
    right = left + 64LL * ink.width;
    pen += g.ax;
    visible.push_back(g);
  }
  if (visible.empty())
    return;

  std::vector<Glyph> reference;
  string pixels;
  for (const auto& input : inputs)
  {
    profile::checkpoint();
    auto run = face.shape(input, params);
    if (run.glyphs.empty() || run.missing)
      return;
    if (reference.empty() && visible.size() == 1 && run.glyphs.size() == 1 && points.size() == 2 &&
        points.back().cp >= 0x1f3fb && points.back().cp <= 0x1f3ff)
    {
      auto base = rawImage(face, run, w, h, foreground);
      if (base.status == RasterStatus::Ready)
      {
        if (base.data != p.image->data)
          pixels = "Different preview";
        else if (std::any_of(base.data.begin(), base.data.end(), [](Rgba c) { return c.a; }) &&
                 sameStrike(face, visible.front().id, run.glyphs.front().id, w, h, foreground))
          pixels = "Same preview";
      }
    }
    reference.insert(reference.end(), run.glyphs.begin(), run.glyphs.end());
  }
  if (!pixels.empty())
    p.observation =
        (visible.front().id == reference.front().id ? "Same GID · " : "Different GID · ") + pixels + " vs base";
  else if (visible.size() == 1 && inputs.size() == 1)
    p.observation = visible.front().id == reference.front().id ? "Same GID as base" : "Different GID vs base";
  else if (visible.size() == 1)
    p.observation = visible.front().id == reference.front().id ? "Same GID as first part"
                    : std::none_of(reference.begin(), reference.end(),
                                   [&](const Glyph& g) { return g.id == visible.front().id; })
                        ? "Distinct GID vs parts"
                        : "GID matches a part";
  else if (separate &&
           std::equal(visible.begin(), visible.end(), reference.begin(), reference.end(), samePosition))
    p.observation = "Matches separate parts";
  else
    return;
  p.evidence = inputs.size() == 1 ? "Base" : "Shaped separately";
  for (const auto& g : reference)
    p.evidence += " #" + to_string(g.id);
  if (!pixels.empty())
    p.evidence += " · Compared at " + to_string(w) + " × " + to_string(h) + " px";
  if (visible.size() > 1)
    p.evidence += " · Same advances and offsets, disjoint horizontal ink bounds";
  p.evidence += ". Splitting changes context and cannot establish semantic support.";
}
} // namespace explorer
