// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "face.h"
#include FT_COLOR_H
#include <memory>

namespace explorer
{
// Load the base metrics before any paint masks reuse the FreeType glyph slot.
struct BaseGlyph
{
  BaseGlyph(FT_Face face, unsigned gid);
  FT_Error error;
#ifdef HAVE_FT_COLRV1
  FT_OpaquePaint root{};
  bool hasPaint;
#endif
};

// FreeType strikes borrow the slot. COLRv1 strikes own premultiplied BGRA
// pixels so the same sampler can consume them after the renderer returns.
struct Raster
{
  FT_Glyph_Metrics metrics{};
  FT_Bitmap bitmap{};
  int left = 0, top = 0;
  RasterStatus status = RasterStatus::Failed;
  std::unique_ptr<FT_Color[]> colrPixels;

  bool isColr() const { return bool(colrPixels); }
  void allocateColr(int x, int y, int w, int h)
  {
    static_assert(sizeof(FT_Color) == 4);
    colrPixels = std::make_unique<FT_Color[]>(size_t(w) * h);
    left = x;
    top = y;
    metrics.horiBearingX = x * 64;
    metrics.horiBearingY = y * 64;
    metrics.width = w * 64;
    metrics.height = h * 64;
    bitmap.width = w;
    bitmap.rows = h;
    bitmap.pitch = 4 * w;
    bitmap.pixel_mode = FT_PIXEL_MODE_BGRA;
    bitmap.buffer = reinterpret_cast<unsigned char*>(colrPixels.get());
  }
};

#ifdef HAVE_FT_COLRV1
// The experimental and stable FT_COLR_Paint and FT_ColorStop layouts differ.
// Both inspector and renderer must check before asking FreeType to write them.
inline constexpr bool fixedStopOffsets = sizeof(FT_ColorStop::stop_offset) == sizeof(FT_Fixed);
inline bool compatiblePaintApi(FT_Face face)
{
  FT_Int major, minor, patch;
  FT_Library_Version(face->glyph->library, &major, &minor, &patch);
  return (major > 2 || minor >= 13) == fixedStopOffsets;
}
RasterStatus renderColr(FT_Face face, unsigned gid, FT_OpaquePaint root, FT_Color foreground, Raster& out);
#endif
} // namespace explorer
