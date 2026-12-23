// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "theme.h"
#include "font/catalog.h"
namespace explorer::theme
{
Typography resolve(const Catalog& catalog)
{
  for (auto family : {"Noto Sans", "Noto Sans CJK KR", "DejaVu Sans"})
  {
    bool normal = false, hasLight = false, hasMedium = false;
    for (const auto& f : catalog.fonts)
      if (f.family == family && f.slant == FC_SLANT_ROMAN && f.width == FC_WIDTH_NORMAL)
      {
        normal |= f.weight == regular;
        hasLight |= f.weight == light;
        hasMedium |= f.weight == medium;
      }
    if (normal)
      return {family, hasLight ? light : regular, hasMedium ? medium : regular};
  }
  return {};
}
} // namespace explorer::theme
