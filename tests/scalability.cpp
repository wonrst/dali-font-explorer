// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "ui/matching.h"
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
  check(!w.cells.empty() && w.filtered.empty() && w.info.empty(), "unfiltered grid uses the cmap directly");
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
  s.toggles.insert("byId");
  s["glyph"] = "1";
  build();
  check(w.filtered.size() == 1 && s.gid == 1, "exact decimal glyph ID");
  for (auto query : {"01", "1a", "-1", "999999999999"})
  {
    s["glyph"] = query;
    build();
    check(w.filtered.empty(), "reject noncanonical or invalid glyph ID");
  }
  s.toggles.erase("byId");
  s["glyph"].clear();
  s.go(Fonts, DetailsTab);
  build();
  check(!w.info.empty(), "details");
  ++s.refresh;
  s.go(Settings);
  build();
  check(!w.inspection && w.glyphInfo.empty() && w.cells.empty() && w.filtered.empty(), "release glyph data");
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
  std::set<string> unique;
  for (int i = 0; i < emojiCount(); ++i)
    check(unique.insert(emojiAt(i).text).second, "exact sequence deduplication");
  check(unique.count("❤") && unique.count("❤︎") && unique.count("❤️"), "presentation selectors");
  auto verifyLabels = [&](const Frame& f)
  {
    check(std::is_sorted(f.emojiLabels.begin(), f.emojiLabels.end()), "ordered fallback cells");
    for (size_t i = 0; i < f.emojiLabels.size(); ++i)
      check(f.labels.at(f.window.slot + i).value == emojiAt(f.emojiLabels[i]).text, "fallback identity");
  };
  verifyLabels(emoji);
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
  s["emojiForm"] = "VS15 / VS16";
  s["emoji"] = "❤︎";
  auto filtered = build();
  verifyLabels(filtered);
  check(filtered.emojiLabels == std::vector<int>{s.emojiIndex} && filtered.selectedRow == 0,
        "VS15 search identity");
  s["emoji"].clear();
  s.go(Fonts, SequencesTab);
  s["seqVersion"] = "18.0";
  auto sequences = build();
  check(w.scan.results.size() == size_t(emojiCount()) && w.emojiHits.size() == 19,
        "independent version filter");
  check(w.scan.singleGids.size() == w.scan.results.size(), "one bounded glyph index for the current face");
  for (int i = 0; i < emojiCount(); ++i)
    check(bool(w.scan.singleGids[i]) == (emojiAt(i).qualified() && w.scan.results[i] == SequenceStatus::Single),
          "sharing counts exclude other spellings, missing glyphs and ambiguous runs");
  auto scanCalls = profile::stats.hbCalls, scanLoads = profile::stats.loads;
  auto again = build();
  check(scanCalls == profile::stats.hbCalls && scanLoads == profile::stats.loads &&
            sequences.images == again.images,
        "stable sequence selection reuses the face scan, rows and preview");
  s["seqVersion"] = "";
  s["seqType"] = "Flag";
  build();
  check(w.emojiHits.size() == 259 && profile::stats.hbCalls - scanCalls < 100, "filter without full rescan");
  s.toggles.insert("customSeq");
  s["seqCustom"] = "U+2764 FE0E";
  build();
  check(w.scan.previews.size() == 3 && w.scan.previews[1].text == "❤︎" && w.scan.previews[2].text == "❤️",
        "variation selector inputs preserved");
  s["seqCustom"] = "U+2764 FE0F";
  scanCalls = profile::stats.hbCalls;
  scanLoads = profile::stats.loads;
  build();
  check(profile::stats.hbCalls == scanCalls && profile::stats.loads == scanLoads,
        "reuse the variation comparison");
  s["seqCustom"] = "a";
  build();
  check(w.scan.previews.size() == 1, "custom literal is not a variation name search");
  s["seqCustom"] = "👩‍💻";
  auto custom = build();
  check(w.scan.previews.size() == 1 && w.scan.previews[0].text == "👩‍💻" &&
            custom.conditions.find("U+1F469 U+200D U+1F4BB") != string::npos,
        "one custom input");
  scanCalls = profile::stats.hbCalls;
  scanLoads = profile::stats.loads;
  build();
  check(profile::stats.hbCalls == scanCalls && profile::stats.loads == scanLoads,
        "reuse custom sequence evidence");
  auto scanKey = w.scan.key;
  s["features"] = "liga=0";
  build();
  check(w.scan.key != scanKey, "sequence shaping conditions");
  s["features"].clear();
  s.toggles.erase("customSeq");
  s.go(Shaping);
  s["text"] = "office AV";
  s["lang"] = "en";
  auto output = build();
  check(output.images.size() == 2, "one shaping preview and one glyph strip");
  s.first["output"] = 1;
  check(build().images.front() == output.images.front(), "reuse the run while scrolling glyphs");
  s.toggles.erase("baseline");
  check(build().images.front() != output.images.front(), "paint invalidation");
  s.toggles.insert("baseline");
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
  auto candidates = build();
  auto key = w.matchKey;
  auto beforeScroll = profile::stats.hbCalls;
  s.first["candidates"] = 1;
  check(!candidates.images.empty() && build().images == candidates.images &&
            profile::stats.hbCalls == beforeScroll,
        "candidate scroll reuses shaping and pixels");
  s["text"] = "骨";
  check(build().images != candidates.images && w.matchKey == key, "text updates preview without rematching");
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
  key = w.matchKey;
  s.go(Fallback, 1);
  auto summary = build();
  check(summary.report().find("Original request") != string::npos, "pipeline summary");
  s.toggles.insert("pattern");
  auto pattern = build();
  check(pattern.report().find("FcConfigSubstitute()") != string::npos && w.matchKey == key, "pattern reuse");
  PatternValue familyA{"Family, A", FcTypeString, FcValueBindingStrong};
  PatternValue familyB{"Family B", FcTypeString, FcValueBindingWeak};
  check(propertyChange({familyA, familyB, familyA}, {familyA, familyA, familyB}) == "Reordered" &&
            propertyChange({familyA}, {familyA}) == "Unchanged" && propertyChange({familyA}, {}) == "Removed" &&
            propertyChange({}, {familyA}) == "Added" && propertyChange({familyA}, {familyB}) == "Changed",
        "ordered pattern values");
  auto ranks = compareRanks(PatternValues{familyA, familyB, familyA}, PatternValues{familyB, familyA},
                            [](auto& item) { return item.text; });
  check(ranks.previous == std::vector<int>({2, 1}) && ranks.next == std::vector<int>({2, 1, 0}) &&
            ranks.reordered && ranks.added == 0 && ranks.removed == 1,
        "one-to-one ranks");
  auto weak = familyA;
  weak.binding = FcValueBindingWeak;
  check(propertyChange({familyA}, {weak}) == "Binding changed", "binding change");
  s.go(Fallback, 3);
  s["compare"] = "ko-KR,ko_KR,ko_kr,default,ko-KR";
  s["text"] = "office á مرحبا";
  auto overview = build();
  check(overview.images.size() == 5 && overview.images[0].second == overview.images[4].second,
        "duplicate tag keeps one preview");
  auto calls = profile::stats.hbCalls;
  s.languageView = ComparisonView::Glyphs;
  auto glyphs = build();
  check(profile::stats.hbCalls == calls && glyphs.images == overview.images,
        "comparison reuses shapes and pixels");
  check(glyphs.report().find("UTF-8") != string::npos, "glyph ranges");
  auto ref = std::find_if(glyphs.hits.begin(), glyphs.hits.end(),
                          [](auto& hit) { return hit.tip == "Use ko_KR as reference"; });
  check(ref != glyphs.hits.end(), "reference control");
  ref->action(s);
  build();
  check(s.reference == 1 && s.langRow == 0 && profile::stats.hbCalls == calls, "reference swap reuses shapes");
  s.languageView = ComparisonView::Candidates;
  s.choice = "report";
  auto report = build();
  check(report.s.details.find("Input language   ko_KR") != string::npos &&
            report.s.details.find("Input language   ko-KR") != string::npos &&
            report.s.details.find("FcFontSort candidates") != string::npos,
        "full comparison report");
  s.details.clear();
  auto activate = [&](const Frame& frame, const string& tip)
  {
    auto hit = std::find_if(frame.hits.begin(), frame.hits.end(), [&](auto& h) { return h.tip == tip; });
    check(hit != frame.hits.end(), "missing control " + tip);
    hit->action(s);
  };
  const string manual = "x-demo,ko-KR,ko_KR,ko_kr,default,ko-KR";
  s.setLanguages(manual);
  activate(build(), "Choose languages");
  check(s.reference == 2 && s.langRow == 1, "keep reference and target on insertion");
  calls = profile::stats.hbCalls;
  s["choice"] = "Serbian";
  s.reset("choice");
  check(build().choiceKey(s, "Return", false), "toggle first search result");
  auto draft = build();
  check(s["compare"] == manual && s["languageDraft"] == manual + ",sr-Cyrl" && profile::stats.hbCalls == calls,
        "picker defers analysis and preserves custom and repeated tags");
  activate(draft, "Apply");
  check(s["compare"] == manual + ",sr-Cyrl", "apply in selection order");
  activate(build(), "Choose languages");
  activate(build(), "Remove ko_KR");
  activate(build(), "Apply");
  check(s["compare"] == "x-demo,ko-KR,ko_kr,default,ko-KR,sr-Cyrl" && s.reference == 0 && s.langRow == 1,
        "removed reference falls back to a different row");
  auto tags = s["compare"];
  activate(build(), "Presets");
  activate(build(), "Text only");
  activate(build(), "Cyrillic");
  check(s["text"] == cyrillicSample && s["compare"] == tags, "text-only preset");
  activate(build(), "Presets");
  auto presets = build();
  for (string name : {"CJK Regional", "Cyrillic", "Latin", "Arabic", "Hebrew", "Indic", "Southeast Asian",
                      "Emoji", "Mixed scripts"})
  {
    s = presets.s;
    activate(presets, name);
    auto langs = split(s["compare"], ',');
    check(langs.size() > 1 && langs.front() == "default" &&
              std::count(langs.begin(), langs.end(), "default") == 1,
          name + " starts with a single default");
    if (name == "CJK Regional")
      check(s["text"] == cjkSample && s["compare"] == "default,ko-KR,ja-JP,zh-CN,zh-TW,zh-HK",
            "fallback preset applies suggested languages by default");
  }
  s["compare"] = defaultLanguages;
  s.reset("compare");
  activate(build(), "Choose languages");
  calls = profile::stats.hbCalls;
  s["choice"] = "Bengali";
  s.reset("choice");
  check(build().choiceHit >= 0, "Unicode script alias for Bangla");
  activate(build(), "Cancel");
  build();
  check(calls == profile::stats.hbCalls, "cancel reuses visible comparisons across cache eviction");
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
    s.loadPath = path;
    ++s.reload;
    build();
    check(w.comparisons.empty() && w.matchKey.empty(), "same path reload");
    auto req = Request{};
    auto result = w.evaluate(req, s.configPath, 0);
    check(result->match.stages[1].text(FC_FAMILY).find(family) != string::npos, "changed XML");
    check(result != w.evaluate(req, {}, 0), "custom and system cache entries are distinct");
  }
  // Fontconfig may accept a missing required include with diagnostics.
  // Missing optional rules must still be usable without a warning.
  for (bool optional : {false, true})
  {
    std::ofstream(path) << "<fontconfig><include ignore_missing=\"" << (optional ? "yes" : "no") << "\">"
                        << path << ".absent</include></fontconfig>";
    s.loadPath = path;
    ++s.reload;
    build();
    if (optional)
      check(w.configError.empty() && !w.configWarning, "optional include");
    else
      check(!w.configError.empty() || w.configWarning, "unresolved required include");
  }
  auto loaded = w.custom.get();
  auto global = FcConfigGetCurrent();
  for (auto bad : {string(path) + ".absent", string(path)})
  {
    std::ofstream(path) << "<fontconfig><match></fontconfig>";
    s.loadPath = bad;
    ++s.reload;
    build();
    check(!w.configError.empty() && w.custom.get() == loaded && s.configPath == path,
          "failed reload preserves active config");
  }
  ++s.refresh;
  build();
  check(w.custom.get() == loaded && s.configPath == path && FcConfigGetCurrent() == global,
        "F5 preserves custom");
  s.langRow = 4;
  s.first["order"] = 7;
  s.first["languageRows"] = 1;
  s.toggles.insert("configCompare");
  auto comparison = build();
  check(comparison.report().find("No match") != string::npos && comparison.images.size() == 1,
        "valid empty configuration has no best face");
  for (auto key : {"text", "lang", "family", "size"})
    check(std::any_of(comparison.fields.begin(), comparison.fields.end(),
                      [&](auto& field) { return field.key == key; }),
          "shared input " + string(key));
  check(s.langRow == 4 && s.first["order"] == 7 && s.first["languageRows"] == 1,
        "language row and scroll isolation");
  check(s.languageView == ComparisonView::Candidates && s.configView == ComparisonView::Match,
        "independent comparison views");
  s.configPath.clear();
  build();
  check(w.current(s) == w.system.get() && w.custom.get() == loaded, "loaded but inactive");
  s.loadPath = "";
  ++s.reload;
  build();
  check(!w.custom && w.customPath.empty() && !s.on("configCompare") && FcConfigGetCurrent() == global,
        "isolated config unload");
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
