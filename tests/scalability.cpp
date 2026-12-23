// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "ui/workspace.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
using namespace explorer;
namespace
{
void check(bool value, const string& message)
{
  if (!value)
    throw std::runtime_error(message);
}
void run()
{
  auto all = characters("", "", "", "", false, true);
  check(all.size() == 0x110000 && all.getRangeCount() == 1 && all.charAt(0x10ffff) == 0x10ffff,
        "complete range");
  check(characters("", "Basic Latin", "", "", false).size() == 128, "block spaces");
  check(characters("", "basic_latin", "Latn", "Lu", false).size() == 26, "intersect ICU properties");
  check(characters("LATIN CAPITAL LETTER GHA", "", "", "", false).contains(0x1a2), "ICU correction alias");
  check(characters("CJK UNIFIED IDEOGRAPH-9AA8", "", "", "", false).contains(0x9aa8), "generated name");
  check(characters("U+D800", "", "", "", false).contains(0xd800), "direct surrogate");
  Workspace w;
  State s;
  auto build = [&]
  {
    auto frame = w.build(s, 1380, 870);
    check(frame.s.notice.empty() || frame.s.notice == "System catalog refreshed", frame.s.notice);
    s = frame.s;
    s.notice.clear();
    return frame;
  };
  auto first = build();
  check(w.active && w.cells.empty() && w.info.empty(), "lazy preview");
  s.first["fonts"] = 3;
  check(build().images.back().second == first.images.back().second, "family scroll reuses preview");
  s.first["fonts"] = 0;
  s.toggles.erase("baseline");
  check(build().images.back().second->bands.empty(), "preview guide invalidation");
  s.toggles.insert("baseline");
  auto id = s.fontId;
  auto n = w.catalog.fonts.size();
  Filter filter;
  filter.weight = 80;
  for (auto i : w.catalog.find(filter))
    check(w.catalog.fonts[i].weight == 80 || w.catalog.fonts[i].variable, "weight");
  s.go(Fonts, GlyphsTab);
  auto a = build();
  check(!w.cells.empty() && w.info.empty(), "lazy cmap");
  auto original = a.images.at(1).second->data;
  auto scroll = a.scrolls.at(1);
  check(scroll.offsetAt(scroll.r.y - 1) == 0 && scroll.offsetAt(scroll.r.y + scroll.r.h) == scroll.maximum,
        "thumb bounds");
  if (scroll.maximum > 0)
    for (int y = scroll.r.y; y <= scroll.r.y + scroll.r.h - scroll.thumbHeight; ++y)
    {
      auto snapped = scroll.thumbY(scroll.offsetAt(y));
      check(scroll.thumbY(scroll.offsetAt(snapped)) == snapped, "thumb round trip");
    }
  auto hit = profile::stats.hits;
  auto same = build();
  check(profile::stats.hits > hit && same.images.at(1).second->data == original, "tile hit");
  s.first["glyphs"] = 50000;
  auto end = build();
  check(end.images.back().second == a.images.back().second, "scroll reuses inspection");
  check(end.images.size() == a.images.size() && end.labels.size() <= a.labels.size() + 2, "bounded grid");
  s.first["glyphs"] = 0;
  check(build().images.at(1).second->data == original, "recycled pixels");
  s["size"] = "19";
  check(build().images.at(1).second->data != original, "size invalidation");
  s["size"] = "32";
  check(build().images.at(1).second->data == original, "size return");
  auto metrics = w.glyphInfo;
  auto analysisFace = w.active.get();
  auto originalPpem = analysisFace->pixels();
  for (int zoom : {80, 100, 125, 150, 160})
  {
    s.zoom = zoom;
    auto grid = build();
    auto& [r, image] = grid.images.back();
    check(image->inspection && image->inspection->width == std::lround(r.w * (zoom / 100.f)) &&
              image->inspection->height == std::lround(r.h * (zoom / 100.f)),
          "inspection uses device pixels");
    check(image->data == a.images.back().second->data, "inspection preserves the original strike");
    check(w.glyphInfo == metrics && w.active.get() == analysisFace &&
              grid.images.at(1).second->data == original,
          "zoom keeps glyph metrics and cached grid");
    s.go(Fonts);
    auto preview = build();
    auto& [rect, raw] = preview.images.back();
    check(raw->w == std::lround(rect.w * (zoom / 100.f)) && raw->h == std::lround(rect.h * (zoom / 100.f)),
          "raw preview device dimensions");
    check(w.active.get() == analysisFace && w.active->pixels() == originalPpem, "logical size");
    if (zoom == 100)
      check(raw->data == first.images.back().second->data, "unscaled preview unchanged");
    s.go(Fonts, GlyphsTab);
  }
  s.zoom = 100;
  s.go(Fonts, DetailsTab);
  build();
  check(!w.info.empty(), "details");
  ++s.refresh;
  s.go(Settings);
  build();
  check(w.generation == 1 && w.catalog.fonts.size() == n && s.fontId == id && !w.active &&
            w.gridTiles.count() == 0,
        "refresh");
  s.go(Unicode, 1);
  s.toggles.insert("allCodes");
  s.toggles.insert("charGrid");
  s.first["characterGrid"] = 9999999;
  auto unicode = build();
  check(
      std::any_of(unicode.labels.begin(), unicode.labels.end(), [](auto& a) { return a.value == "U+10FFFF"; }),
      "last scalar");
  s.go(Unicode, EmojiTab);
  s.toggles.insert("emojiTiles");
  auto emoji = build();
  check(std::set<string>(w.emoji.begin(), w.emoji.end()).size() == w.emoji.size(),
        "exact sequence deduplication");
  check(w.emoji[0] != w.emoji[1] && w.emoji[1] != w.emoji[2], "presentation selectors");
  auto verifyLabels = [&](const Frame& f)
  {
    check(std::is_sorted(f.emojiLabels.begin(), f.emojiLabels.end()), "ordered fallback cells");
    for (size_t i = 0; i < f.emojiLabels.size(); ++i)
      check(f.labels.at(f.window.slot + i).value == w.emoji.at(f.emojiLabels[i]), "fallback identity");
  };
  verifyLabels(emoji);
  check(emoji.emojiLabels.size() >= 2 && emoji.emojiLabels[0] == 0 && emoji.emojiLabels[1] == 1,
        "text presentation stays on the Label path");
  s.emojiIndex = 13;
  auto changed = build();
  check(changed.selectedRow != emoji.selectedRow && changed.images == emoji.images,
        "selection changes geometry only");
  s.first["emojiGrid"] = 1;
  auto moved = build();
  verifyLabels(moved);
  size_t reused = 0;
  for (size_t i = 0; i < emoji.images.size(); ++i)
    reused += emoji.images[i].second == moved.images.at(i).second;
  check(reused + 1 == emoji.images.size(), "only the entering emoji row changes");
  s.first["emojiGrid"] = 0;
  auto returned = build();
  for (size_t i = 0; i < emoji.images.size(); ++i)
    check(emoji.images[i].second->data == returned.images.at(i).second->data, "round trip pixels");
  check(w.thumbnails.tiles.memory() <= 2 * 1024 * 1024, "emoji thumbnail budget");
  s.first["emojiGrid"] = 999999;
  auto lastPage = build();
  verifyLabels(lastPage);
  check(lastPage.emojiLabels.size() <= 80 && lastPage.images.size() == emoji.images.size(),
        "bounded grid on the final page");
  s["emoji"] = w.emoji[1];
  auto filtered = build();
  verifyLabels(filtered);
  check(filtered.emojiLabels == std::vector<int>{1} && filtered.selectedRow == 0, "VS15 search identity");
  s["emoji"].clear();
  s.go(Shaping);
  s["text"] = "office AV";
  s["lang"] = "en";
  check(build().images.size() == 2, "one shaping preview and one glyph strip");
  check(!w.thumbnails.face && w.emojiRows.empty(), "release grid face and row references");
  auto old = w.shaped.key;
  s["features"] = "liga=0,kern=0";
  build();
  check(w.shaped.key != old, "feature invalidation");
  s["lang"] = "ja";
  s["direction"] = "rtl";
  build();
  check(w.shaped.result.direction == "rtl" && w.shaped.result.language == "ja", "language direction");
  s.go(Fallback);
  build();
  auto key = w.matchKey;
  s["text"] = "骨";
  build();
  check(w.matchKey == key, "non-charset cache");
  s.toggles.insert("charset");
  build();
  check(key != w.matchKey, "charset mode");
  key = w.matchKey;
  s["text"] = "한";
  build();
  check(key != w.matchKey, "charset invalidation");
  key = w.matchKey;
  s.toggles.erase("trim");
  build();
  check(key != w.matchKey, "trim invalidation");
  s.go(Fallback, 3);
  build();
  check(w.comparisons.size() <= 12 && w.comparisonBytes <= 12 * 1024 * 1024, "match budget");
  s.go(Configuration, 2);
  char path[] = "/tmp/explorer-test-XXXXXX";
  int fd = mkstemp(path);
  check(fd >= 0, "temporary XML");
  close(fd);
  for (auto family : {"serif", "monospace"})
  {
    std::ofstream(path)
        << "<fontconfig><match target=\"pattern\"><edit name=\"family\" mode=\"prepend\"><string>" << family
        << "</string></edit></match></fontconfig>";
    s.configPath = path;
    ++s.reload;
    build();
    check(w.comparisons.empty() && w.matchKey.empty(), "same path reload");
    auto result = match(w.custom.get(), Request{});
    check(result.stages[1][0].second.find(family) != string::npos, "changed XML");
  }
  s.langRow = 4;
  s.first["order"] = 7;
  s.first["languageRows"] = 1;
  s.go(Configuration, 3);
  build();
  check(s.langRow == 4 && s.first["order"] == 7 && s.first["languageRows"] == 1,
        "language row and scroll isolation");
  unlink(path);
  Tiles tiles(1800);
  for (unsigned i = 0; i < 200; ++i)
  {
    tiles.get({"", i, 12, 12, panel}, [] { return Image(12, 12, panel); });
    check(tiles.memory() <= 1800, "tile budget");
  }
  auto bytes = tiles.memory();
  auto large = tiles.get({"", 999, 100, 100, panel}, [] { return Image(100, 100, panel); });
  check(large->data.size() == 10000 && bytes == tiles.memory(), "oversize tile is not retained");
  check(tiles.count() < 4 && profile::stats.evictions, "tile eviction");
}
} // namespace
int main()
{
  run();
  FcFini();
  std::cout << "Range, grid, refresh, rendering and cache checks passed\n";
}
