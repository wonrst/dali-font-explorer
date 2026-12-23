// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "ui/workspace.h"
#include <algorithm>
#include <iostream>

using namespace explorer;

int main(int argc, char** argv)
{
  if (argc != 2)
    return 1;
  Font font;
  font.file = argv[1];
  EmojiThumbnails cache;
  cache.face = std::make_unique<Face>(font, 32);
  auto& face = *cache.face;
  cache.missingSvgHooks = true; // A previous SVG-only glyph failed on this face.
  for (auto text : {"😀", "🇪🇨", "🪂"})
  {
    SequenceScan::Preview preview;
    preview.text = text;
    auto points = decode(text);
    SequenceScan{}.preview(preview, face, {}, 100, 80, &points);
    const auto& shape = preview.shape;
    if (shape.glyphs.size() != 1 || shape.missing)
    {
      std::cerr << "Expected a single glyph for " << text << '\n';
      return 1;
    }
    auto gid = shape.glyphs.front().id;
    int index = cache.glyphs.size();
    cache.glyphs.push_back(EmojiThumbnails::unknown);
    auto thumb = cache.get(index, text);
    auto strike = glyphImage(face, gid, 300, 200, {}, true);
    if (!thumb || !thumb->colr || cache.get(index, text) != thumb || !strike.colr || !preview.image->colr ||
        preview.raster.size() != 1)
    {
      std::cerr << "GID " << gid << " failed to use COLRv1. " << strike.issue() << '\n';
      return 1;
    }
    bool color = false, left = false, right = false, top = false, bottom = false;
    for (int y = 0; y < strike.h; ++y)
      for (int x = 0; x < strike.w; ++x)
      {
        auto p = strike.data[y * strike.w + x];
        if (std::max({p.r, p.g, p.b}) > p.a)
        {
          std::cerr << "Non-premultiplied pixel in GID " << gid << '\n';
          return 1;
        }
        if (!p.a)
          continue;
        color |= p.r != p.g || p.b != p.g;
        left |= x == 0;
        right |= x == strike.w - 1;
        top |= y == 0;
        bottom |= y == strike.h - 1;
      }
    const auto& ink = preview.raster.front();
    auto& g = *strike.inspection;
    if (ink.width != strike.w || ink.height != strike.h || ink.left != g.left || ink.top != -g.top || !color ||
        !left || !right || !top || !bottom || g.advance != shape.glyphs.front().ax / 64.f ||
        g.bearingX != g.left || g.bearingY != g.top || g.boxWidth != strike.w || g.boxHeight != strike.h)
    {
      std::cerr << "Unexpected color, bounds or metrics for GID " << gid << '\n';
      return 1;
    }
  }
}
