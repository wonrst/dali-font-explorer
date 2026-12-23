// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "matching.h"
#include <algorithm>
#include <unicode/locid.h>
#include <unicode/uchar.h>

namespace explorer
{
void Frame::presetButton(Rect r)
{
  btn(r, "Presets",
      [](State& v)
      {
        v.choice = v.page == Fallback ? "presetPair" : "presets";
        v.reset("choice");
      });
}

void Frame::languageField(Rect r, bool sideB)
{
  string key = sideB ? "langB" : "lang";
  field({r.x, r.y, r.w - 40, r.h}, key, sideB ? "Language B" : "Language");
  btn(
      {r.x + r.w - 37, r.y, 37, r.h}, "⌄",
      [key](State& v)
      {
        v.choice = key;
        v["choice"].clear();
        v.reset("choice");
      },
      false, sideB ? "Choose language B" : "Choose language");
}

void State::setLanguages(string value)
{
  auto& current = input["compare"];
  if (current == value)
    return;
  // Match exact spellings by occurrence, including duplicate and custom tags.
  auto tags = split(value, ',');
  auto ranks = compareRanks(split(current, ','), tags, [](const string& tag) { return tag; });
  auto follow = [&](int row) { return row >= 0 && row < int(ranks.next.size()) ? ranks.next[row] - 1 : -1; };
  int ref = follow(reference), target = follow(langRow);
  current = std::move(value);
  reset("compare");
  reference = ref >= 0 ? ref : (tags.size() > 1 && target == 0 ? 1 : 0);
  langRow = target >= 0 && target != reference ? target : (tags.size() > 1 && reference == 0 ? 1 : 0);
}

namespace
{
struct Language
{
  string tag, name, script, search;
};

std::vector<Language> languageList()
{
  using icu::Locale;
  const auto& en = Locale::getEnglish();
  std::vector<Language> out{{"default", "System Default", "", "system default omit language"}};
  std::set<string> preferred;
  auto add = [&](const string& tag)
  {
    UErrorCode error = U_ZERO_ERROR;
    auto locale = Locale::forLanguageTag(tag, error);
    auto likely = locale;
    likely.addLikelySubtags(error);
    if (U_FAILURE(error))
      return;
    icu::UnicodeString text;
    Language item;
    item.tag = tag;
    locale.getDisplayName(en, text).toUTF8String(item.name);
    likely.getDisplayScript(en, text).toUTF8String(item.script);
    string region;
    likely.getDisplayCountry(en, text).toUTF8String(region);
    item.search = fold(tag + " " + item.name + " " + item.script + " " + likely.getScript() + " " + region);
    // Unicode script names can differ from the English locale name (Bengali / Bangla).
    auto script = u_getPropertyValueEnum(UCHAR_SCRIPT, likely.getScript());
    if (auto name = u_getPropertyValueName(UCHAR_SCRIPT, script, U_LONG_PROPERTY_NAME))
      item.search += " " + fold(name);
    out.push_back(std::move(item));
  };
  // Keep common regional tags first. Supplement them with languages and explicit
  // scripts from ICU, without listing every region or changing analysis input.
  for (string tag :
       {"ko-KR", "ja-JP", "zh-CN", "zh-TW", "zh-HK",   "en-US",   "fr-FR",  "de-DE", "es-ES", "pt-BR",
        "it-IT", "ru-RU", "uk-UA", "bg-BG", "sr-Cyrl", "sr-Latn", "mk-MK",  "el-GR", "tr-TR", "ar",
        "fa-IR", "ur-PK", "he",    "hi-IN", "bn-BD",   "ta-IN",   "th-TH",  "vi-VN", "id-ID", "km-KH",
        "my-MM", "ka-GE", "hy-AM", "am-ET", "zh-Hans", "zh-Hant", "az-Arab"})
  {
    add(tag);
    preferred.insert(tag);
    preferred.insert(tag.substr(0, tag.find('-')));
  }
  auto first = out.size();
  int32_t count;
  auto locales = Locale::getAvailableLocales(count);
  for (int i = 0; i < count; ++i)
  {
    const auto& loc = locales[i];
    if (!*loc.getLanguage() || *loc.getCountry() || *loc.getVariant())
      continue;
    string tag = loc.getLanguage();
    if (*loc.getScript())
      tag += string("-") + loc.getScript();
    if (!preferred.count(tag))
      add(tag);
  }
  std::sort(out.begin() + first, out.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
  return out;
}

void apply(State& v)
{
  v.setLanguages(std::move(v["languageDraft"]));
  v.choice.clear();
}

void removeTag(string& value, int index)
{
  size_t start = 0;
  for (int i = 0; i < index; ++i)
  {
    auto next = value.find(',', start);
    if (next == string::npos)
      return;
    start = next + 1;
  }
  auto end = value.find(',', start);
  if (end == string::npos)
    value.erase(start ? start - 1 : 0);
  else
    value.erase(start, end + 1 - start);
}

void choiceRow(Frame& f, Rect r, int index, bool checked, Action action, const string& tip)
{
  f.box(r, checked ? selected : panel, 5);
  if (index == f.s.first["choiceCursor"])
  {
    f.choiceHit = f.hits.size();
    f.box({r.x, r.y + 5, 3, r.h - 10}, accent, 1);
  }
  f.hit(r, std::move(action), tip);
}

int startRow(Frame& f, Rect area, int count, int size)
{
  int rows = std::max(1, area.h / size);
  int start = f.scroll(area, "choice", count, rows);
  f.s.first["choiceCursor"] =
      std::clamp(f.s.first["choiceCursor"], start, std::max(start, std::min(count, start + rows) - 1));
  return start;
}

void picker(Frame& f, Rect r)
{
  static const auto list = languageList();
  int x = r.x, y = r.y, right = x + r.w;
  const auto& key = f.s.choice;
  const bool multi = key == "languages";
  int side = multi ? std::clamp(r.w / 3, 262, 385) : 0;
  int w = multi ? r.w - side - section : r.w;
  const char* title = multi ? "Choose languages" : "Choose language";
  if (f.s.page == Shaping)
    title = key == "langB" ? "Language B" : "Language A";
  f.text({x, y, 206, 36}, title, 20, fg, true);
  f.field({x + 212, y, r.w - (multi ? 420 : 316), 36}, "choice", "Search name, code, region or script");
  if (multi)
    f.btn({right - 98, y, 98, 36}, "Apply", apply, true);
  auto query = fold(f.s["choice"]);
  std::vector<const Language*> results;
  for (const auto& lang : list)
    if (lang.search.find(query) != string::npos)
      results.push_back(&lang);
  auto tags = multi ? split(f.s["languageDraft"], ',') : std::vector<string>{};
  y += 47;
  int sx = right - side;
  f.text({x + 44, y, w - 316, 30}, "Language   ·   " + to_string(results.size()), 13, dim, true);
  f.text({x + w - 268, y, 140, 30}, "Script", 13, dim, true);
  f.text({x + w - 106, y, 95, 30}, "Tag", 13, dim, true);
  if (multi)
    f.text({sx + 8, y, side - 100, 30}, "Selected   ·   " + to_string(tags.size()), 14, fg, true);
  if (!tags.empty())
    f.btn({right - 86, y, 86, 28}, "Clear all", [](State& v) { v["languageDraft"].clear(); });
  y += 38;
  int h = r.h - 122;
  constexpr int row = 41;
  int start = startRow(f, {x, y, w, h}, results.size(), row);
  if (results.empty())
    f.text({x + 12, y, w - 20, 40}, "No matching languages", 14, dim);
  for (int i = start; i < std::min(int(results.size()), start + h / row); ++i)
  {
    const auto& lang = *results[i];
    bool on = multi ? std::find(tags.begin(), tags.end(), lang.tag) != tags.end()
                    : (lang.tag == "default" ? f.s[key].empty() : f.s[key] == lang.tag);
    Rect b{x, y + (i - start) * row, w - 10, row - 3};
    choiceRow(
        f, b, i, on,
        [tag = lang.tag](State& v)
        {
          if (v.choice != "languages")
          {
            v[v.choice] = tag == "default" ? "" : tag;
            v.reset(v.choice);
            if (v.page == Shaping)
              v.first["output"] = v.first["diff"] = 0;
            v.choice.clear();
            return;
          }
          auto& raw = v["languageDraft"];
          auto items = split(raw, ',');
          auto found = std::find(items.begin(), items.end(), tag);
          if (found != items.end())
            removeTag(raw, found - items.begin());
          else
          {
            if (!raw.empty() && raw.back() != ',')
              raw += ',';
            raw += tag;
            v.first["selectedTags"] = items.size();
          }
        },
        lang.name + "   ·   " + lang.tag);
    if (multi || on)
      f.box({x + 13, b.y + 10, 18, 18}, on ? accent : line, 4);
    if (on)
      f.text({x + 13, b.y + 8, 18, 22}, "✓", 13, panel, true, true);
    else if (multi)
      f.box({x + 14, b.y + 11, 16, 16}, panel, 3);
    f.text({x + 44, b.y, w - 318, b.h}, lang.name, 14, on ? accent : fg, on);
    f.text({x + w - 268, b.y, 158, b.h}, lang.script, 13, dim);
    f.text({x + w - 106, b.y, 94, b.h}, lang.tag, 14, blue);
  }
  if (!multi)
  {
    f.text({x, y + h + 5, w - 445, 30}, "Current   " + (f.s[key].empty() ? "System Default" : f.s[key]), 13,
           dim);
    f.text({right - 440, y + h + 5, 440, 30},
           "Ctrl+F  Search     ↑ ↓  Navigate     Enter  Select     Esc  Cancel", 13, dim);
    return;
  }
  start = f.scroll({sx, y, side, h}, "selectedTags", tags.size(), h / row);
  if (tags.empty())
    f.text({sx + 8, y, side - 16, 40}, "Choose a language to add it", 14, dim);
  for (int i = start; i < std::min(int(tags.size()), start + h / row); ++i)
  {
    Rect b{sx, y + (i - start) * row, side - 10, row - 3};
    f.box(b, panel, 5);
    f.text({sx + 6, b.y, 35, b.h}, to_string(i + 1), 12, dim, false, true);
    f.text({sx + 45, b.y, b.w - 83, b.h}, tags[i].empty() ? "Omitted" : tags[i], 14, fg, true);
    f.text({sx + b.w - 32, b.y, 30, b.h}, "×", 17, dim, false, true);
    f.hit(
        b,
        [i, tag = tags[i]](State& v)
        {
          auto& raw = v["languageDraft"];
          auto items = split(raw, ',');
          if (i < int(items.size()) && items[i] == tag)
            removeTag(raw, i);
        },
        "Remove " + tags[i]);
  }
  f.text({x, y + h + 5, r.w, 30},
         "Ctrl+F  Search     ↑ ↓  Navigate     Enter  Toggle     Ctrl+Enter  Apply     Esc  Cancel", 13, dim);
}

void presets(Frame& f, Rect r)
{
  struct Preset
  {
    const char *name, *text, *detail;
    void (*compare)(State&) = nullptr;
  };
  static constexpr auto arabic = "العربية مرحبا", thai = "ภาษาไทย น้ำ", kerning = "AVATAR To WA";
  static const std::vector<Preset> fallback = {
      {"CJK Regional", cjkSample, "default,ko-KR,ja-JP,zh-CN,zh-TW,zh-HK"},
      {"Cyrillic", cyrillicSample, "default,ru-RU,bg-BG,sr-Cyrl,uk-UA,mk-MK"},
      {"Latin", "office affinity café Ångström", "default,en-US,fr-FR,de-DE,tr-TR"},
      {"Arabic", arabic, "default,ar,fa-IR,ur-PK"},
      {"Hebrew", "שָׁלוֹם עוֹלָם", "default,he,yi"},
      {"Indic", "नमस्ते दुनिया", "default,hi-IN,mr-IN,ne-NP"},
      {"Southeast Asian", thai, "default,th-TH"},
      {"Emoji", "👩‍💻 👍🏽 🇰🇷 ❤️‍🔥", "default,en-US,ko-KR,ja-JP"},
      {"Mixed scripts", "Hello 한글 日本語 中文 العربية 😀", "default,en-US,ko-KR,ja-JP,zh-CN,ar"}};
  static const std::vector<Preset> shaping = {
      {"Ligature", "office AV", "Standard ligatures   ·   ffi"},
      {"Kerning", kerning, "Pair spacing   ·   AV, To, WA"},
      {"Combining marks", "a\u0301 e\u0308 n\u0303    á ë ñ", "Decomposed (NFD) and composed (NFC) in one run"},
      {"Arabic joining", arabic, "Contextual forms and joining"},
      {"Indic shaping", "नमस्ते क्षि", "Conjuncts and vowel reordering"},
      {"Thai shaping", thai, "Vowels and tone marks"},
      {"CJK regional", cjkSample, "Localized forms   ·   try Korean and Japanese"},
      {"Cyrillic regional", cyrillicSample, "Localized forms   ·   try Russian, Bulgarian and Serbian"},
      {"Emoji sequences", "👩‍💻 👍🏽 🇰🇷 ❤️‍🔥    ❤\uFE0E ❤\uFE0F",
       "ZWJ, modifier, flag and presentation   ·   VS15 and VS16 in one run"},
      {"Mixed scripts", "Hello 한글 العربية", "One HarfBuzz run   ·   a single script and direction"}};
  static const std::vector<Preset> pairs = {
      {"Ligature", "office affinity fi", "A   liga=1      B   liga=0",
       [](State& s) { s.compareFeature("liga"); }},
      {"Kerning", kerning, "A   kern=1      B   kern=0", [](State& s) { s.compareFeature("kern"); }},
      {"CJK regional", cjkSample, "Language A   ko-KR      B   ja-JP",
       [](State& s)
       {
         s["lang"] = "ko-KR";
         s["langB"] = "ja-JP";
       }},
      {"Cyrillic regional", cyrillicSample, "Language A   ru-RU      B   bg-BG", [](State& s)
       {
         s["lang"] = "ru-RU";
         s["langB"] = "bg-BG";
       }}};
  bool shape = f.s.page == Shaping, both = f.s.choice == "presetPair";
  const auto& examples = !shape ? fallback : both ? pairs : shaping;
  int count = examples.size();
  int x = r.x, y = r.y, w = r.w;
  f.text({x, y, 190, 36}, "Presets", 20, fg, true);
  f.btn(
      {x + 192, y, 110, 36}, "Text only",
      [](State& v)
      {
        v.choice = "presets";
        v.reset("choice");
      },
      !both);
  f.btn(
      {x + 308, y, 170, 36}, shape ? "Compare A / B" : "Text + languages",
      [](State& v)
      {
        v.choice = "presetPair";
        v.reset("choice");
      },
      both);
  const char* hint =
      shape ? (both ? "Sets the text and the A/B options shown. Other settings stay unchanged on each side."
                    : "Replaces only the text. Keeps both faces and all shaping options.")
            : (both ? "Select a preset to replace the text and language list with the suggestions below."
                    : "Select a preset to replace the text and keep the current language list.");
  f.text({x, y + 41, w, 30}, hint, 14, dim);
  y += 80;
  int h = r.h - 88, row = std::clamp(h / count, 52, 58);
  int first = startRow(f, {x, y, w, h}, count, row);
  for (int i = first; i < std::min(count, first + h / row); ++i)
  {
    auto p = examples[i];
    Rect b{x, y + (i - first) * row, w - 10, row - 4};
    choiceRow(
        f, b, i, false,
        [p](State& v)
        {
          v.replaceText(p.text);
          if (p.compare)
          {
            p.compare(v);
            v.tab[Shaping] = 1;
          }
          else if (v.choice == "presetPair")
            v.setLanguages(p.detail);
          if (v.page == Shaping)
            v.first["diff"] = v.first["output"] = 0;
          v.choice.clear();
        },
        p.name);
    f.text({x + 14, b.y, 166, b.h}, p.name, 15, fg, true);
    f.text({x + 187, b.y + 1, w - 240, 28}, p.text, 16);
    auto prefix = shape ? "" : both ? "Languages   " : "Suggested   ";
    f.text({x + 187, b.y + 26, w - 240, 21}, string(prefix) + p.detail, 12, both ? accent : dim);
    f.text({x + w - 48, b.y, 32, b.h}, "→", 16, accent, false, true);
  }
}
} // namespace

void languageChoices(Frame& f, Rect r)
{
  bool languages = f.s.choice == "languages";
  f.btn({r.x + r.w - (languages ? 202 : 98), r.y, 98, 36}, "Cancel", [](State& v) { v.choice.clear(); });
  if (f.s.choice == "presets" || f.s.choice == "presetPair")
    presets(f, r);
  else
    picker(f, r);
}

bool Frame::choiceKey(State& v, const string& key, bool ctrl) const
{
  if (v.choice != s.choice || (choiceHit < 0 && v.choice != "languages"))
    return false;
  if (key == "Return" || key == "KP_Enter")
  {
    if (ctrl && v.choice == "languages")
      apply(v);
    else if (choiceHit >= 0 && (fields.empty() || v["choice"] == s.input.at("choice")))
      hits[choiceHit].action(v);
    return true;
  }
  if ((key != "Down" && key != "Up") || choiceHit < 0)
    return false;
  auto& cursor = v.first["choiceCursor"];
  const auto& sc = scrolls.front();
  cursor = std::clamp(cursor + (key == "Down" ? 1 : -1), 0, sc.maximum + sc.count - 1);
  auto& top = v.first["choice"];
  top = std::clamp(top, cursor - sc.count + 1, cursor);
  return true;
}
} // namespace explorer
