// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "font/face.h"
#include "unicode/emoji.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <unistd.h>

using namespace explorer;
using std::string;
using Clock = std::chrono::steady_clock;
namespace
{
int checks = 0;
void require(bool ok, const string& what)
{
  if (!ok)
    throw std::runtime_error(what);
  ++checks;
}
template <typename F> void rejects(F f, const string& what)
{
  try
  {
    f();
  }
  catch (const std::exception&)
  {
    ++checks;
    return;
  }
  throw std::runtime_error("Accepted " + what);
}
double ms(Clock::time_point begin)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
}
bool ink(const Image& image)
{
  return std::any_of(image.data.begin(), image.data.end(), [&](Rgba c) { return c != image.data[0]; });
}
void bitmaps()
{
  // Deliberate padding after each source row. Decode packed pixels most significant first.
  uint8_t bytes[]{0x1b, 0xff, 0xa0, 0xff};
  FT_Bitmap b{};
  b.buffer = bytes;
  b.pitch = 2;
  b.rows = 2;
  b.width = 4;
  auto mask = [&](FT_Pixel_Mode mode)
  {
    b.pixel_mode = mode;
    Image img(b.width, b.rows, 0, true);
    img.blit(b, 0, 0, 1, 0xffffff);
    return img.data;
  };
  auto mono = mask(FT_PIXEL_MODE_MONO);
  require(mono[0].a == 0 && mono[3].a == 255 && mono[4].a == 255 && mono[5].a == 0, "packed mono");
  auto two = mask(FT_PIXEL_MODE_GRAY2);
  require(two[0].a == 0 && two[1].a == 85 && two[2].a == 170 && two[3].a == 255, "gray2");
  b.width = 2;
  b.buffer += 2;
  b.pitch = -2;
  auto four = mask(FT_PIXEL_MODE_GRAY4);
  require(four[0].a == 170 && four[1].a == 0 && four[2].a == 17 && four[3].a == 187, "gray4 negative pitch");
  auto gray = mask(FT_PIXEL_MODE_GRAY);
  require(gray[0] == Rgba{160, 160, 160, 160} && gray[2].a == 27, "gray coverage");
  Image alpha(2, 2, 0, true);
  alpha.blit(b, 0, 0, 1, 0x800000);
  require(alpha.data[0] == Rgba{80, 0, 0, 160}, "tinted gray coverage");
  rejects([&] { mask(FT_PIXEL_MODE_LCD); }, "LCD bitmap");

  uint8_t colors[]{4, 16, 64, 128, 0, 0, 0, 0, 255, 0, 0, 255, 0, 0, 0, 0};
  b.buffer = colors;
  b.pitch = 8;
  b.pixel_mode = FT_PIXEL_MODE_BGRA;
  Image raw(2, 2, 0, true);
  raw.blit(b, 0, 0, 1, 0);
  require(raw.data[0] == Rgba{64, 16, 4, 128} && raw.data[2] == Rgba{0, 0, 255, 255}, "premultiplied BGRA");
  raw.blit(b, 0, 0, 1, 0);
  require(raw.data[0] == Rgba{96, 24, 6, 192}, "overlapping color glyphs");
  Image reduced(1, 1, 0, true);
  reduced.blit(b, 0, 0, .5, 0);
  require(reduced.data.front() == Rgba{16, 4, 65, 96}, "filter premultiplied channels");
  Image clipped(1, 1, 0xffffff);
  clipped.blit(b, 0, -1, 1, 0);
  require(clipped.data.front() == opaque(0x0000ff), "clipped bitmap");
}
void strings()
{
  auto test = analyze("🇰🇷❤️👩‍💻");
  require(test.units == 11 && test.points.size() == 7 && test.clusters.size() == 3 &&
              test.points.back().byte == 21 && test.points.back().unit == 9,
          "emoji counts");
  require(test.visible.find("[VS16]") != string::npos && test.visible.find("[ZWJ]") != string::npos,
          "invisibles");
  require(analyze("").points.empty() && analyze("").clusters.empty(), "empty");
  require(analyze("A\t\r\n \u00a0\u200b\u200c\u2060\u00ad\u202e\u2069").visible ==
              "A[TAB][CR][LF][SPACE][NBSP][ZWSP][ZWNJ][WJ][SHY][RLO][PDI]",
          "controls");
  require(analyze("é").clusters.size() == 1 && analyze("한글").clusters.size() == 2 &&
              analyze("한").clusters.size() == 1,
          "combining");
  require(analyze("ABC שלום مرحبا").bidi.size() >= 2, "bidi");
  require(analyze("骨한مאअ").scripts.size() == 5, "scripts");
  require(normalization("é")[1].second == "é" && normalization("é")[2].second == "é", "NFC NFD");
  require(normalization("ﬁ")[3].second == "fi" && normalization("ﬁ")[4].second == "fi", "compatibility");
  require(parseCode("😀") == 0x1f600 && parseCode("0x1F600") == 0x1f600 && parseCode("U+1F600") == 0x1f600,
          "code");
  require(properties(0xd800)[3].second.find("Surrogate") != string::npos &&
              properties(0x0378)[3].second.find("Unassigned") != string::npos,
          "non scalars");
  rejects([] { decode("\xc0\x80"); }, "overlong UTF-8");
  rejects([] { decode("\xed\xa0\x80"); }, "UTF-8 surrogate");
  rejects([] { fromCodes("DFFF"); }, "surrogate");
  rejects([] { fromCodes("110000"); }, "out of range");
  require(fromCodes("0x1f469 U+200D 1f4bb") == "👩‍💻" && fromCodes("0") == string(1, 0), "builder");
  require(changePoint("A😀B", 1, 1) == "AB😀" && changePoint("A😀B", 1, 0) == "AB", "point edits");
  auto exports = encodings("😀A");
  require(exports[8].second == "\"\\uD83D\\uDE00\\u0041\"" &&
              exports[6].second == "u8\"\\xF0\\x9F\\x98\\x80\\x41\"",
          "escaped bytes and JSON");
  require(code(0) == "U+0000" && code(0x10ffff) == "U+10FFFF" && hex(0xfe0f, 6) == "00FE0F",
          "scalar formatting");
  auto list = searchEmoji("");
  require(list.size() == 3963 && emojiCount() == 5779 && searchEmoji("", {}, "18.0").size() == 19,
          "Emoji 18.0 release totals");
  require(searchEmoji("U+1F469 200D 1F4BB") == searchEmoji("👩‍💻") &&
              searchEmoji("woman technologist").size() == 6,
          "whole sequence and name search");
  require(searchEmoji("", {}, {}, "VS15 / VS16").size() == 742 &&
              searchEmoji("", {}, {}, "component").size() == 9,
          "variation pairs and components");
  require(searchEmoji("cracking face", {}, "18.0") == searchEmoji("1FAEB"), "new emoji");
  auto start = Clock::now();
  auto hits = characters("GRINNING FACE", "Emoticons", "", "So", true);
  require(hits.contains(0x1f600), "name filter");
  require(!characters("ARABIC", "", "Arabic", "Lo", false).isEmpty(), "Arabic filter");
  std::cout << "Unicode " << unicodeVersion() << ", " << list.size() << " fully-qualified, 2 searches "
            << ms(start) << " ms\n";
  start = Clock::now();
  auto large = analyze(string(50000, 'a') + "😀");
  require(large.clusters.size() == 50001 && large.units == 50002, "long");
  std::cout << "50001 scalars " << ms(start) << " ms\n";
}
void fonts()
{
  auto cfg = configuration();
  auto start = Clock::now();
  Catalog cat(cfg.get());
  std::set<string> ids, families;
  for (auto& f : cat.fonts)
  {
    require(ids.insert(f.id()).second, "duplicate pattern");
    families.insert(f.family);
  }
  std::cout << cat.fonts.size() << " patterns, " << families.size() << " families, enumerate " << ms(start)
            << " ms\n";
  require(!cat.fonts.empty(), "empty catalog");
  auto full = cat.find({});
  require(full.size() == cat.fonts.size(), "filters");
  Filter filter{};
  filter.character = "U+0041";
  for (auto i : cat.find(filter))
    require(cat.fonts[i].supports(65), "coverage filter");
  bool variable = false, color = false, ttc = false, tt = false, cff = false;
  for (auto& f : cat.fonts)
  {
    if ((f.variable && !variable) || (f.color && !color) || ((f.index & 65535) && !ttc) ||
        (f.format == "TrueType" && !tt) || (f.format == "CFF" && !cff))
    {
      Face face(f, 34);
      auto shape = face.shape(f.color ? "👩‍💻" : "A", {});
      require(!shape.glyphs.empty(), "shape");
      auto img = render(face, shape, 200, 144, {});
      std::cout << f.title() << " #" << f.index << "  " << face.axisInfo << " " << shape.x / 64. << "px\n";
      auto map = face.cmap();
      require(!map.empty(), "cmap");
      require(!face.details(f).empty(), "metadata");
      auto gid = shape.glyphs.front().id;
      require(!face.glyphDetails(gid).empty(), "glyph");
      if (f.color && f.supports(0x1f469))
        require(ink(img), "bitmap");
      if (f.supports(65) && !f.color)
      {
        if (!FT_HAS_COLOR(face.get()))
          require(colorThumbnail(face, gid, 44, 36, 0, false).status != RasterStatus::Ready,
                  "monochrome glyph cannot prove color support");
        auto strike = glyphImage(face, gid, 180, 180, {0, 0xffffff, true, true, true, true}, true);
        require(ink(strike) && strike.inspection, "inspection");
        const auto& guide = *strike.inspection;
        auto slot = face.get()->glyph;
        if (slot->format == FT_GLYPH_FORMAT_OUTLINE && slot->outline.n_points)
          require(!guide.path.empty() && guide.path.front().count == 0, "outline starts with move");
        require(guide.advance == slot->metrics.horiAdvance / 64.f &&
                    guide.bearingX == slot->metrics.horiBearingX / 64.f &&
                    guide.bearingY == slot->metrics.horiBearingY / 64.f,
                "unscaled inspection metrics");
        auto preview = render(face, shape, 200, 144, {0, 0xffffff, true, true});
        require(preview.bands.size() == 3 && preview.data.front().a == 0, "separate preview guides");
      }
      if (f.variable && face.axisInfo.find("wght=400  [200 … 700") != string::npos)
      {
        Face heavier(f, 34, "wght=650");
        require(heavier.axisInfo.find("wght=650") != string::npos, "axis");
        require(glyphImage(face, gid, 128, 128, {}).data != glyphImage(heavier, gid, 128, 128, {}).data,
                "axis rendering changed");
      }
      variable |= f.variable;
      color |= f.color;
      ttc |= bool(f.index & 65535);
      tt |= f.format == "TrueType";
      cff |= f.format == "CFF";
    }
  }
  std::cout << "variable=" << variable << " color=" << color << " collection=" << ttc << " TrueType=" << tt
            << " CFF=" << cff << "\n";
  Font invalid;
  invalid.file = "/nonexistent/explorer.ttf";
  rejects([&] { Face f(invalid, 24); }, "bad file");
  invalid.file = "/dev/null";
  rejects([&] { Face f(invalid, 24); }, "invalid file");
  Request req{"sans-serif", "ko_KR", "Hello 안녕하세요 骨 こんにちは مرحبا 😀"};
  req.charset = true;
  start = Clock::now();
  auto m = match(cfg.get(), req);
  std::cout << "match " << ms(start) << " ms\n";
  require(m.stages.size() == 4 && !m.sorted.empty() && m.stages[0].text(FC_CHARSET) != "—", "pipeline charset");
  auto points = decode(req.text + utf8(0x10ffff));
  size_t missing = 0;
  for (auto p : points)
  {
    auto first =
        std::find_if(m.sorted.begin(), m.sorted.end(), [&](auto& font) { return font.supports(p.cp); });
    int rank = first == m.sorted.end() ? -1 : int(first - m.sorted.begin());
    require(m.firstFcHit(p.cp) == rank, "first supporting candidate");
    missing += rank < 0;
  }
  require(m.firstFcHit(0x10ffff) < 0 && m.missingCount(points) == missing, "missing coverage");
  auto faceCopy = m.best;
  require(m.best.sameFace(faceCopy), "face identity");
  ++faceCopy.index;
  require(!m.best.sameFace(faceCopy), "different face in same file");
  Face common(m.best, 32);
  require(common.shape(utf8(0x10ffff), {}).missing == 1, "missing glyph");
  require(common.shape("", {}).glyphs.empty(), "empty shape");
  rejects([&] { common.shape("a\xf0\x9f", {}); }, "shape rejects incomplete UTF-8");
  rejects([] { sequence("a\x80"); }, "sequence rejects malformed UTF-8");
  require(!common.preview(req.text, {}).glyphs.empty(), "mixed preview");
  auto latin = common.preview("office", {});
  auto rtl = common.preview("אב", {});
  auto lines = common.preview("office\r\nאב\u2028\n", {});
  require(lines.lineBreaks ==
                  std::vector<size_t>{latin.glyphs.size(), lines.glyphs.size(), lines.glyphs.size()} &&
              lines.glyphs.size() == latin.glyphs.size() + rtl.glyphs.size() &&
              lines.x == std::max(latin.x, rtl.x) && lines.missing == latin.missing + rtl.missing,
          "paragraph breaks and empty lines");
  for (size_t i = 0; i < rtl.glyphs.size(); ++i)
  {
    auto& g = lines.glyphs[latin.glyphs.size() + i];
    require(g.id == rtl.glyphs[i].id && g.cluster == rtl.glyphs[i].cluster + 8, "bidi line byte offsets");
  }
  auto two = render(common, common.preview("A\nA", {}), 160, 160, {});
  auto painted = [](Rgba v) { return v != opaque(0xffffff); };
  auto middle = two.data.begin() + 160 * 80;
  require(std::any_of(two.data.begin(), middle, painted) && std::any_of(middle, two.data.end(), painted),
          "both lines are visible");
  rejects([&] { common.glyphDetails(common.get()->num_glyphs); }, "invalid glyph");
  auto tmp = std::filesystem::temp_directory_path() / ("dfe-" + std::to_string(getpid()) + ".conf");
  auto before = FcConfigGetCurrent();
  {
    std::ofstream config(tmp);
    config << "<fontconfig><alias><family>ExplorerTest</family><prefer><family>serif</family></prefer></"
              "alias></fontconfig>";
  }
  auto isolated = configuration(tmp);
  std::filesystem::remove(tmp);
  req.family = "ExplorerTest";
  auto test = match(isolated.get(), req);
  require(test.stages[1].text(FC_FAMILY).find("serif") != string::npos && test.sorted.empty() &&
              FcConfigGetCurrent() == before,
          "configuration isolation");
  rejects([&] { configuration(tmp); }, "missing config");
  auto child = tmp.string() + ".child";
  std::ofstream(child) << "<fontconfig><match></fontconfig>";
  std::ofstream(tmp) << "<fontconfig><include>" << child << "</include></fontconfig>";
  rejects([&] { configuration(tmp); }, "malformed included XML");
  std::filesystem::remove(tmp);
  std::filesystem::remove(child);
}
} // namespace
int main()
{
  try
  {
    bitmaps();
    strings();
    fonts();
    FcFini();
    std::cout << checks << " checks passed\n";
  }
  catch (const std::exception& e)
  {
    std::cerr << e.what() << "\n";
    return 1;
  }
}
