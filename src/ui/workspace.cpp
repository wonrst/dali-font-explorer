// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "matching.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <sys/stat.h>
namespace explorer
{
namespace
{
const std::vector<string> exampleTexts = {"The quick brown fox jumps over the lazy dog.",
                                          "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
                                          "abcdefghijklmnopqrstuvwxyz",
                                          "0123456789",
                                          "안녕하세요. 반갑습니다.",
                                          cjkSample,
                                          "こんにちは。",
                                          cyrillicSample,
                                          "مرحبا بالعالم",
                                          "😀 ❤️ 👨‍👩‍👧‍👦 🇰🇷",
                                          "Hello 안녕하세요 骨 こんにちは مرحبا 😀",
                                          "🇰🇷❤️👩‍💻",
                                          "office AV é"};
}
int integer(const string& t, int lo, int hi, const string& label)
{
  int value;
  auto result = std::from_chars(t.data(), t.data() + t.size(), value);
  if (result.ec != std::errc() || result.ptr != t.data() + t.size() || value < lo || value > hi)
    throw std::invalid_argument(label + " must be " + to_string(lo) + " … " + to_string(hi));
  return value;
}
string flatten(const Rows& rows)
{
  string out;
  for (auto& [k, v] : rows)
    out += k + "\t" + v + "\n";
  return out;
}
void State::replaceText(const string& value)
{
  auto& text = input["text"];
  if (value == text)
    return;
  previousText = std::make_shared<const string>(std::move(text));
  text = value;
  reset("text");
}
void State::resetComparison(bool configs)
{
  if (configs)
    first["configOrder"] = first["priority"] = first["configMatch"] = first["configGlyphs"] = 0;
  else
    first["order"] = first["languageGlyphs"] = first["languageMatch"] = 0;
}
void State::reset(const string& key)
{
  if (key == "search" || key == "format" || key == "langFilter" || key == "contains" || key == "weightFilter" ||
      key == "glyph" || key == "glyphBlock")
    supportError.clear();
  if (key == "path" || key == "index")
    input["pinAxes"].clear();
  if (key == "pathB" || key == "indexB")
    input["axesB"].clear();
  if (key == "text")
  {
    point = 0;
    first["points"] = first["runs"] = first["output"] = first["build"] = 0;
  }
  else if (key == "search" || key == "format" || key == "langFilter" || key == "contains" ||
           key == "weightFilter")
    first["fonts"] = 0;
  else if (key == "char" || key == "block" || key == "scriptFilter" || key == "category")
    first["characters"] = first["characterGrid"] = 0;
  else if (key == "glyph" || key == "glyphBlock")
  {
    first["glyphs"] = first["glyphInfo"] = 0;
    gid = -1;
  }
  else if (key == "compare")
  {
    reference = first["languageRows"] = 0;
    langRow = 1;
  }
  else if (key == "choice")
    first["choice"] = first["choiceCursor"] = 0;
  else if (key == "rules")
    first["files"] = first["xml"] = 0;
  else if (key.rfind("emoji", 0) == 0)
    first["emoji"] = first["emojiGrid"] = 0;
  else if (key == "seqCustom")
    first["seqInfo"] = 0;
  else if (key.rfind("seq", 0) == 0)
  {
    toggles.erase("customSeq");
    first["seqGrid"] = first["seqList"] = first["seqInfo"] = 0;
  }
  else if (key == "family" || key == "lang")
    candidate = first["candidates"] = 0;
  if (key == "compare" || key == "family" || key == "lang" || key == "text" || key == "size" ||
      key == "weight" || key == "width" || key == "slant" || key == "charset" || key == "trim")
  {
    resetComparison(false);
    if (key != "compare")
    {
      resetComparison(true);
      first["pattern"] = 0;
    }
  }
}
int State::inputDelay(const string& key) const
{
  // Cheap filters can run immediately. Name scans check for cancellation on the worker.
  // Coalesce edits that can issue several Fontconfig matches or reshape a long input.
  if (page == Fallback || page == Configuration)
    return page == Fallback && tab[Fallback] >= 3 ? 50 : 25;
  if (key == "text" && input.at(key).size() > 4096)
    return 50;
  if (page == Shaping || key == "axes" || key == "glyphBlock")
    return 20;
  return 0;
}
void State::chooseFont(const string& id)
{
  if (fontId != id)
  {
    gid = -1;
    first["seqInfo"] = 0;
    toggles.erase("enlarge");
    input["axes"] = "";
    if (!pinned("B"))
      input["axesB"].clear();
    first["glyphs"] = first["info"] = first["styles"] = 0;
  }
  fontId = id;
}
LabelSpec& Frame::text(Rect r, const string& value, int size, unsigned color, bool emphasis, bool center)
{
  labels.push_back({r, value, size, color, emphasis, center, false, {}, {}, {}});
  return labels.back();
}
string Frame::report() const
{
  string result = conditions;
  for (auto& field : fields)
    if (auto it = s.input.find(field.key); it != s.input.end() && !it->second.empty())
      result += field.key + " = " + it->second + "\n";
  for (auto& label : labels)
    if (!label.action && label.r.x >= 180 && label.r.y >= 65 && label.r.y < h - 32 && label.value != "px" &&
        !label.value.empty() && !label.specimen)
      result += label.value + "\n";
  return result;
}
void Frame::hit(Rect r, Action action, string tip)
{
  hits.push_back({r, std::move(action), std::move(tip)});
}
void Frame::btn(Rect r, const string& title, Action fn, bool on, string tip)
{
  box(r, on ? selected : button, radius);
  text({r.x + 3, r.y, r.w - 6, r.h}, title, 13, on ? accent : fg, true, true).action = true;
  hit(r, std::move(fn), tip.empty() ? title : tip);
}
void Frame::toggle(Rect r, const string& title, const string& key)
{
  btn(
      r, (s.on(key) ? "✓  " : "") + title,
      [key](State& v)
      {
        if (!v.toggles.erase(key))
          v.toggles.insert(key);
        if (key == "mono" || key == "color" || key == "variable")
          v.reset("search");
        if (key == "customSeq")
        {
          v.first["seqInfo"] = 0;
          v.toggles.erase("seqVersions");
        }
        if (key == "byId")
        {
          v.first["glyphs"] = 0;
          v.gid = -1;
        }
        if (key == "emojiOnly" || key == "allCodes")
          v.first["characters"] = v.first["characterGrid"] = 0;
        if (key == "charset" || key == "trim")
        {
          v.first["candidates"] = v.candidate = 0;
          v.reset(key);
        }
      },
      s.on(key));
}
void Frame::field(Rect r, const string& key, const string& hint, bool multi)
{
  fields.push_back({r, key, hint, multi});
}
void Frame::tabs(Rect r, const std::vector<string>& titles)
{
  box({r.x, r.y + r.h - 1, r.w, 1}, line);
  int x = r.x;
  int i = 0;
  for (auto& t : titles)
  {
    int width = std::min(int(t.size() * 8 + 30), r.w / int(titles.size()));
    bool chosen = s.tab[s.page] == i;
    Rect area{x, r.y, width, r.h};
    text(area, t, 14, chosen ? accent : dim, true, true).action = true;
    if (chosen)
      conditions += t + "\n";
    if (chosen)
      box({x, r.y + r.h - 2, width, 2}, accent, 1, true);
    hit(area, [i](State& v) { v.tab[v.page] = i; }, t);
    x += width;
    ++i;
  }
}
int Scroll::thumbY(int first) const
{
  return r.y + (maximum ? int(std::lround(double(first) * (r.h - thumbHeight) / maximum)) : 0);
}
int Scroll::offsetAt(int top) const
{
  int travel = r.h - thumbHeight;
  return travel > 0 ? int(std::lround(double(std::clamp(top - r.y, 0, travel)) * maximum / travel)) : 0;
}
int Frame::scroll(Rect r, const string& key, int total, int visible)
{
  visible = std::max(1, visible);
  int maximum = std::max(0, total - visible);
  int start = s.first[key] = std::clamp(s.first[key], 0, maximum);
  int h = maximum ? std::min(r.h, std::max(16, r.h * visible / total)) : r.h;
  scrolls.push_back({r, key, maximum, visible, h});
  if (maximum)
  {
    int y = scrolls.back().thumbY(start);
    box({r.x + r.w - 5, r.y, 4, r.h}, line, 2);
    box({r.x + r.w - 5, y, 4, h}, thumb, 2);
  }
  return start;
}
Grid Frame::grid(Rect r, const string& key, int items, int minWidth, int height)
{
  const int columns = std::max(1, r.w / minWidth), rows = std::max(1, r.h / height);
  const int top = scroll(r, key, (items + columns - 1) / columns, rows);
  return {columns, r.w / columns, top, rows, top * columns, std::min(items, (top + rows) * columns)};
}
void Frame::inspect(Rect r, const string& title, const string& value)
{
  hit(
      r,
      [value](State& v)
      {
        v.details = value;
        v.first["detail"] = 0;
      },
      title + "   •   " + value);
}
void Frame::rows(Rect r, const string& key, const Rows& data, int titleWidth)
{
  int count = r.h / 30, start = scroll(r, key, data.size(), count);
  for (int i = start; i < std::min(int(data.size()), start + count); ++i)
  {
    auto& [k, v] = data[i];
    int y = r.y + (i - start) * 30;
    row(r, y, k, v, titleWidth, key != "detail");
  }
}
void Frame::row(Rect r, int y, const string& k, const string& v, int titleWidth, bool expand)
{
  box({r.x, y + 29, r.w - 10, 1}, line);
  if (titleWidth)
    text({r.x + 5, y, titleWidth - 6, 29}, k, 13, dim);
  text({r.x + titleWidth + 6, y, r.w - titleWidth - 20, 29}, v, 14);
  if (expand)
    inspect({r.x, y, r.w - 11, 29}, k, v);
}
int Frame::size()
{
  return integer(s["size"], 6, 256, "Pixel size");
}
Params Frame::params()
{
  auto pinnedKey = s.pinned() ? "pinAxes" : "axes";
  return {s["lang"],
          s["script"],
          s["direction"],
          s["features"],
          s[pinnedKey],
          size(),
          s["level"].empty() ? 0 : integer(s["level"], 0, 2, "Cluster level")};
}
Paint Frame::paint()
{
  if (s.page == Fonts && s.tab[Fonts] == PreviewTab)
  {
    auto parse = [&](const string& text, unsigned& value)
    {
      unsigned color = 0;
      auto r = std::from_chars(text.data(), text.data() + text.size(), color, 16);
      if (text.size() == 6 && r.ec == std::errc() && r.ptr == text.data() + text.size())
        value = color;
      else
        s.notice = "Enter six RGB hex digits. Showing the last valid color.";
    };
    parse(s["bg"], s.background);
    parse(s["fg"], s.foreground);
  }
  return {s.background, s.foreground, s.on("baseline"), s.on("metrics"), s.on("grid"), s.on("outline")};
}
void Frame::preview(Rect r, const string& family, int weight, int width, int slant, const Paint& p)
{
  box(r, p.bg, 5);
  auto& l = text({r.x + 12, r.y, r.w - 24, r.h}, s["text"], size(), p.fg);
  l.specimen = true;
  l.family = family;
  l.weight = weight;
  l.width = width;
  l.slant = slant;
  l.language = s["lang"];
  if (s.page == Fonts)
    l.axes = s["axes"];
}
Font Workspace::selectedFont(const State& s)
{
  if (auto it = extra.find(s.fontId); it != extra.end())
    return it->second;
  auto i = std::find_if(catalog.fonts.begin(), catalog.fonts.end(), [&](const Font& f)
                        { return s.fontId.compare(0, f.file.size(), f.file) == 0 && f.id() == s.fontId; });
  if (i != catalog.fonts.end())
    return *i;
  if (catalog.fonts.empty())
    return {};
  return catalog.fonts.front();
}
string fileIdentity(const Font& f)
{
  string key = f.id();
  struct stat st{};
  if (!stat(f.file.c_str(), &st))
    key += "|" + to_string(st.st_dev) + ":" + to_string(st.st_ino) + ":" + to_string(st.st_size) + ":" +
           to_string(st.st_mtim.tv_sec) + ":" + to_string(st.st_mtim.tv_nsec);
  return key;
}
Face& Workspace::face(const Font& f, int px, const string& axes)
{
  auto key = fileIdentity(f) + "|" + to_string(px) + "|" + axes;
  if (key != faceKey)
  {
    auto next = std::make_unique<Face>(f, px, axes);
    gridTiles.clear();
    scan = {};
    inspection.reset();
    preview = {};
    shaped = {};
    active = std::move(next);
    cells.clear();
    info.clear();
    selectedGid = -1;
    searchKey.clear();
    faceKey = key;
  }
  return *active;
}

void Workspace::refresh(State& s)
{
  bool refresh = s.refresh != generation;
  bool reload = s.reload != configurationVersion && s.loadPath.has_value();
  if (reload)
  {
    // Publish only a complete configuration. A newer UI request can still
    // carry the same load command while this frame is being discarded.
    try
    {
      auto next = s.loadPath->empty() ? Config(nullptr, FcConfigDestroy) : configuration(*s.loadPath);
      bool warning = next && !checkConfigIncludes(*s.loadPath);
      customPath = *s.loadPath;
      configWarning = warning;
      custom = std::move(next);
      configError.clear();
    }
    catch (const std::exception& e)
    {
      configError = e.what();
      reload = false;
    }
    configurationVersion = s.reload;
  }
  if (s.loadPath)
  {
    if (configError.empty())
    {
      s.configPath = customPath;
      s.file.clear();
      s.resetComparison(true);
    }
    s.loadPath.reset();
  }
  if (!refresh && !reload)
    return;
  if (refresh)
  {
    Config next(FcInitLoadConfigAndFonts(), FcConfigDestroy);
    if (!next)
      throw std::runtime_error("Cannot refresh system fonts");
    Catalog updated(next.get());
    system = std::move(next);
    catalog = std::move(updated);
    type = theme::resolve(catalog);
    generation = s.refresh;
    s.supportError.clear();
    filterKey.clear();
    samples.clear();
    familyStrip.reset();
    thumbnails = {};
    emojiRows.clear();
    emojiProbes.clear();
    probed = false;
    s.notice = "System catalog refreshed";
  }
  matchKey.clear();
  matched = {};
  comparisons.clear();
  comparisonBytes = 0;
  files.clear();
  extra.clear();
  faceKey.clear();
  active.reset();
  cells.clear();
  info.clear();
  gridTiles.clear();
  scan = {};
  shaped = {};
}
FcConfig* Workspace::current(const State& s)
{
  return s.configPath.empty() ? system.get() : custom.get();
}
void Workspace::choices(Frame& f, Rect r)
{
  auto& s = f.s;
  if (s.choice == "languages" || s.choice == "lang" || s.choice == "langB" || s.choice == "presets" ||
      s.choice == "presetPair")
    return languageChoices(f, r);
  bool family = s.choice == "family";
  auto options = emojiOptions(s.choice);
  bool catalogChoice = !options.empty();
  f.text({r.x, r.y, 240, 36}, catalogChoice ? "Select filter" : "Choose " + s.choice, 20, fg, true);
  f.field({r.x + 245, r.y, r.w - 345, 36}, "choice", "Filter choices");
  f.btn({r.x + r.w - 90, r.y, 90, 36}, "Cancel", [](State& v) { v.choice.clear(); });
  std::vector<string> choices;
  if (catalogChoice)
    choices = options;
  else if (family)
  {
    choices = {"sans-serif", "serif", "monospace"};
    for (auto& font : catalog.fonts)
      if (font.family != choices.back())
        choices.push_back(font.family);
  }
  else if (s.choice == "weightFilter")
    choices = {"Any weight",   "Thin (0)",        "Extra Light (40)", "Light (50)",       "Regular (80)",
               "Medium (100)", "Semi Bold (180)", "Bold (200)",       "Extra Bold (205)", "Black (210)"};
  else if (s.choice == "sample")
    choices = exampleTexts;
  else
    choices = {"",      "ko",    "ko-KR", "ko-kr", "ko_KR", "ko_kr", "ja-JP",
               "zh-CN", "zh-TW", "zh-HK", "en-US", "ar-SA", "hi-IN", "he-IL",
               "fr-FR", "de-DE", "ru-RU", "uk-UA", "bg-BG", "sr-RS", "mk-MK"};
  auto q = fold(s["choice"]);
  choices.erase(
      std::remove_if(choices.begin(), choices.end(), [&](auto& v) { return fold(v).find(q) == string::npos; }),
      choices.end());
  int n = (r.h - 54) / 38, start = f.scroll({r.x, r.y + 50, r.w, r.h - 50}, "choice", choices.size(), n);
  for (int i = start; i < std::min(start + n, int(choices.size())); ++i)
  {
    Rect b{r.x, r.y + 50 + (i - start) * 38, r.w - 10, 37};
    auto t = choices[i];
    f.box(b, panel);
    f.text({b.x + 14, b.y, b.w - 20, 37}, t.empty() ? "System default" : t, 16);
    f.hit(
        b,
        [t = catalogChoice && t == options.front() ? string{} : t](State& v)
        {
          auto k = v.choice == "sample" ? "text" : v.choice == "language" ? "lang" : v.choice;
          if (k == "text")
            v.replaceText(t);
          else
          {
            if (k == "weightFilter")
            {
              auto pos = t.find('(');
              v[k] = pos == string::npos ? "" : t.substr(pos + 1, t.size() - pos - 2);
            }
            else
              v[k] = t;
            if (k == "seqGroup" || k == "emojiGroup")
            {
              auto form = k.substr(0, k.size() - 5) + "Form";
              if (t == "Component")
                v[form] = "component";
              else if (v[form] == "component")
                v[form].clear();
            }
            if ((k == "seqForm" || k == "emojiForm") && v[k.substr(0, k.size() - 4) + "Group"] == "Component")
              v[k.substr(0, k.size() - 4) + "Group"].clear();
            v.reset(k);
          }
          v.choice.clear();
          v["choice"] = "";
        },
        t);
  }
}
namespace
{
void sharedInputs(Frame& f, Rect& body)
{
  auto& s = f.s;
  int x = body.x, w = body.w, height = f.h;
  int tab = s.tab[s.page];
  bool preview = s.page == Fonts && tab == PreviewTab;
  bool matching = s.page == Fallback || (s.page == Configuration && tab == 2 && s.on("configCompare"));
  bool language = preview || s.page == Shaping || (matching && !(s.page == Fallback && tab == 3));
  bool size = s.page == Shaping || matching || (s.page == Fonts && !(tab == DetailsTab && s.on("fileFaces")));
  bool text = preview || s.page == Shaping ||
              (matching && (s.page != Fallback || tab != 1 || s.on("charset"))) ||
              (s.page == Unicode && (tab == StringTab || tab == BuilderTab));
  int right = x + w;
  int end = right - (language ? 153 : 0) - (size ? 95 : 0);
  if (text)
  {
    int restore = s.previousText ? 88 : 0;
    f.field({x, 65, end - x - 103 - restore, 48}, "text", "Enter or paste test text", true);
    f.btn({end - 92 - restore, 70, 85, 36}, "Samples",
          [](State& v)
          {
            v.choice = "sample";
            v["choice"].clear();
            v.first["choice"] = 0;
          });
    if (restore)
      f.btn(
          {end - 88, 70, 81, 36}, "Restore",
          [](State& v)
          {
            if (v.previousText)
            {
              v["text"] = *v.previousText;
              v.previousText.reset();
              v.reset("text");
            }
          },
          false, "Restore the previous test text");
  }
  else
  {
    body = {x, 70, w, height - 117};
    end = right - (s.page == Fonts ? 570 : 612);
  }
  int line = text ? 70 : 17;
  if (size)
  {
    f.field({end, line, 60, 36}, "size", "Size");
    f.text({end + 66, line, 25, 36}, "px", 14, dim);
  }
  if (language)
  {
    int left = text ? right - 145 : end + 96;
    f.languageField({left, line, 145, 36});
  }
}
} // namespace
Frame Workspace::build(State state, int width, int height)
{
  auto begin = std::chrono::steady_clock::now();
  Frame f{};
  f.s = std::move(state);
  f.w = width;
  f.h = height;
  auto& s = f.s;
  try
  {
    refresh(s);
    if (!custom)
      s.toggles.erase("configCompare");
    if (s.choice == "report")
    {
      s.choice.clear();
      s.first["detail"] = 0;
      analysisReport(f);
    }
  }
  catch (const std::exception& e)
  {
    s.notice = e.what();
  }
  if (s.choice != "languages")
    s.input.erase("languageDraft");
  f.type = type;
  if (s.fontId.empty() && !catalog.fonts.empty())
  {
    Request request;
    request.family = "sans-serif";
    auto best = match(system.get(), request, false).best;
    s.fontId = best.pattern ? best.id() : catalog.fonts.front().id();
    if (best.pattern)
      extra[best.id()] = best;
  }
  if (s.page != Unicode || s.tab[Unicode] != EmojiTab || !s.on("emojiTiles") || !s.details.empty() ||
      !s.choice.empty())
  {
    thumbnails.face.reset();
    if (s.page != Fonts || s.tab[Fonts] != SequencesTab)
      emojiRows.clear();
    // A List/Grid toggle usually returns immediately to the same viewport.
    if (s.page != Unicode || s.tab[Unicode] != EmojiTab)
      thumbnails.tiles.setBudget(EmojiThumbnails::smallBudget);
  }
  if (s.page != Fonts || s.tab[Fonts] != SequencesTab)
    gridTiles.setBudget(4 * 1024 * 1024);
  auto chosen = selectedFont(s);
  if (s.supporting >= 0)
  {
    support(s, chosen);
    chosen = selectedFont(s);
  }
  if (chosen.pattern && chosen.id() != s.fontId)
    s.chooseFont(chosen.id());
  const int side = 166, x = side + 22, w = width - x - 22;
  f.box({0, 0, side, height}, nav);
  f.box({side, 0, 1, height}, line);
  f.box({18, 22, 41, 41}, accent, 10, true);
  f.text({18, 21, 41, 42}, "Aa", 22, panel, true, true);
  f.text({70, 20, 95, 22}, "DALi", 17, fg, true);
  f.text({70, 42, 95, 20}, "Font Explorer", 12, dim);
  const char* pages[] = {"Font Explorer",     "Fallback Inspector",   "Unicode Explorer",
                         "Shaping Inspector", "FontConfig Inspector", "Settings"};
  const char* items[] = {"Fonts", "Fallback", "Unicode", "Shaping", "FontConfig", "Settings"};
  f.text({20, 93, 134, 22}, "WORKSPACE", 11, faint, true);
  for (int i = 0; i < 6; ++i)
  {
    int y = 124 + 46 * i;
    bool a = i == s.page;
    Rect b{10, y, 146, 40};
    if (a)
    {
      f.box(b, selected, 7);
      f.box({10, y + 9, 3, 22}, accent, 1, true);
    }

    f.text({59, y, 96, 40}, items[i], body, a ? accent : dim, a);
    f.hit(
        b,
        [i](State& v)
        {
          v.page = Page(i);
          v.choice.clear();
          v.details.clear();
        },
        string(pages[i]) + "   Ctrl+" + to_string(i + 1));
  }
  f.text({20, height - 187, 126, 23}, "SELECTED FACE", 11, faint, true);
  f.text({20, height - 162, 135, 24}, chosen.family, 14, fg, true);
  f.text({20, height - 138, 135, 22}, chosen.style, 13, dim);
  f.hit({12, height - 188, 145, 73}, [](State& v) { v.go(Fonts); }, chosen.id());
  f.btn({18, height - 87, 30, 29}, "−", [](State& v) { v.zoom = std::max(80, v.zoom - 10); });
  f.text({49, height - 87, 64, 29}, to_string(s.zoom) + "%", 13, dim, true, true);
  f.hit({49, height - 87, 64, 29}, [](State& v) { v.zoom = 100; }, "Reset interface scale to 100%");
  f.btn({114, height - 87, 30, 29}, "+", [](State& v) { v.zoom = std::min(160, v.zoom + 10); });
  f.text({x, 15, w - 470, 39}, pages[s.page], title, fg);
  f.conditions = string(pages[s.page]) + "\n";
  if (s.page == Fonts)
  {
    f.btn({x + w - 473, 18, 112, control}, "Refresh  F5", [](State& v) { ++v.refresh; });
    f.conditions += "System catalog   " + s.fontId + "\n";
  }
  f.text({x + w - 360, 19, 180, 31}, s.configPath.empty() ? "Fallback · System" : "Fallback · Custom", 13,
         s.configPath.empty() ? dim : warning, false, true);
  Rect primary{x + w - 172, 17, 172, control};
  f.box(primary, accent, radius, true);
  f.text(primary, "Copy visible results", 13, panel, true, true);
  f.hit(primary, [](State& v) { v.copy = "@report"; }, "Copy visible results");
  Rect body{x, 129, w, height - 176};
  try
  {
    if (s.page == Settings)
    {
      f.text({x, 80, w, 38}, "Appearance", heading, fg, true);
      f.box({x, 125, w, 135}, panel, radius);
      f.text({x + section, 135, w - 215, 35}, "Modern Light", heading);
      f.text({x + section, 170, w - 215, 32},
             (type.family.empty() ? string("System font") : type.family) + "    /    " +
                 (type.display == light ? "Light · " : "") + "Regular" +
                 (type.emphasis == medium ? " · Medium" : ""),
             theme::body, dim);
      f.text({x + section, 209, w - 210, 32}, "Interface scale    /    Also limited by the window size",
             theme::body, dim);
      f.btn({x + w - 172, 205, 155, control}, "Reset to 100%", [](State& v) { v.zoom = 100; });
      f.text({x, 284, w, 38}, "Font sources", heading, fg, true);
      f.box({x, 330, w, 110}, panel, radius);
      f.text({x + section, 337, w - 220, 40},
             to_string(catalog.fonts.size()) + " installed faces    /    Catalog " + to_string(generation + 1),
             16);
      f.text({x + section, 383, w - 35, 40},
             "Refresh after installing, replacing or removing fonts and changing system rules. Reload custom "
             "XML in FontConfig.",
             13, dim);
      f.btn({x + w - 172, 342, 155, control}, "Refresh fonts   F5", [](State& v) { ++v.refresh; });
      f.text({x, 465, w, 34}, "Keyboard", heading, fg, true);
      f.text({x, 510, w, 32},
             "Ctrl + 1–6    Switch tool        Ctrl + F    Search        Ctrl + L    Test text        Esc    "
             "Close detail        Ctrl + Q    Quit",
             theme::body, dim);
    }
    else if (!s.details.empty())
    {
      f.btn({x, 70, 110, 34}, "‹  Back", [](State& v) { v.details.clear(); });
      f.btn({x + 122, 70, 120, 34}, "Copy value", [](State& v) { v.copy = v.details; });
      f.text({x + 264, 70, w - 270, 34}, "Full value     /     Esc to close", 15, dim);
      Rows lines;
      for (auto& v : split(s.details, '\n'))
      {
        auto chars = decode(v);
        int start = 0, units = 0;
        for (auto c : chars)
        {
          units += c.cp < 128 ? 1 : 2;
          if (units > w / 10)
          {
            lines.emplace_back("", v.substr(start, c.byte - start));
            start = c.byte;
            units = 2;
          }
        }
        lines.emplace_back("", v.substr(start));
      }
      f.rows(body, "detail", lines, 0);
    }
    else if (!s.choice.empty())
      choices(f, {x, 70, w, height - 125});
    else
    {
      sharedInputs(f, body);
      switch (s.page)
      {
      case Settings:
        break;
      case Fonts:
        fonts(f, body, chosen);
        break;
      case Fallback:
        fallback(f, body);
        break;
      case Unicode:
        unicode(f, body);
        break;
      case Shaping:
        shaping(f, body, chosen);
        break;
      case Configuration:
        config(f, body);
        break;
      }
    }
  }
  catch (const std::exception& e)
  {
    s.notice = e.what();
  }
  f.box({0, height - 32, width, 32}, panel);
  f.box({0, height - 32, width, 1}, line);
  bool hasLanguage =
      std::any_of(f.fields.begin(), f.fields.end(), [](auto& field) { return field.key == "lang"; });
  f.text({18, height - 32, width - 340, 32},
         s.notice.empty()
             ? to_string(catalog.fonts.size()) + " faces    /    " + chosen.title() +
                   (hasLanguage ? "    /    " + (s["lang"].empty() ? "System language" : s["lang"]) : "")
             : s.notice,
         13, s.notice.empty() ? dim : warning);
  f.text({width - 310, height - 32, 302, 32}, "Ctrl+1–6   Navigate      •      Right-click   Copy", 12, faint);
  profile::stats.entries = gridTiles.count() + samples.count() + thumbnails.tiles.count();
  profile::stats.bytes = gridTiles.memory() + samples.memory() + thumbnails.tiles.memory();
  f.stats = profile::stats;
  f.elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
  return f;
}
} // namespace explorer
