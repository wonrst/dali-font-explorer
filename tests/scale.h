// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "ui/workspace.h"
#include <algorithm>
#include <stdexcept>
namespace explorer::test
{
// Metadata fixtures deliberately share a real pattern and a backing file.
// These are not independent file loads, distinct TTC faces or Fontconfig matches.
inline Font cjk(Workspace& w)
{
  for (auto& font : w.catalog.fonts)
    if (font.family.find("Noto Sans CJK") != string::npos)
      return font;
  throw std::runtime_error("Install Noto Sans CJK to run this fixture");
}
inline void seed(Workspace& w, State& state, const string& dataset, int count)
{
  auto font = cjk(w);
  state.chooseFont(font.id());
  if (dataset == "fonts")
  {
    auto& catalog = w.catalog;
    catalog.fonts.assign(count, font);
    catalog.keys.resize(count);
    catalog.formats.resize(count);
    for (int i = 0; i < count; ++i)
    {
      auto& item = catalog.fonts[i];
      item.family = "Specimen " + to_string(100000 + i);
      catalog.keys[i] = fold(item.family + " " + item.style + " " + item.file);
      catalog.formats[i] = fold(item.format);
    }
    w.filterKey.clear();
    state.first["fonts"] = 1;
  }
  else if (dataset == "glyphs")
  {
    state.go(Fonts, GlyphsTab);
    auto& face = w.face(font, 32, "");
    w.cells = face.cmap();
    if (count > 0)
      w.cells.resize(std::min(size_t(count), w.cells.size()));
    w.searchKey.clear();
  }
  else if (dataset == "unicode")
  {
    state.go(Unicode, 1);
    state.toggles.insert("charGrid");
    if (count > 0)
      state.toggles.insert("allCodes");
  }
  else if (dataset == "emoji")
  {
    state.go(Unicode, EmojiTab);
    state.toggles.insert("emojiTiles");
  }
}
} // namespace explorer::test
