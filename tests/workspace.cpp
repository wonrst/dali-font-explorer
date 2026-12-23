// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "ui/workspace.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
using namespace explorer;
void require(bool pass, const std::string& message)
{
  if (!pass)
    throw std::runtime_error(message);
}
int main()
{
  {
    Workspace ws;
    State s;
    const int tabs[] = {3, 4, 4, 2, 3, 1};
    for (int width : {1100, 1380})
    {
      int height = width == 1100 ? 740 : 870;
      for (int page = 0; page <= Settings; page++)
        for (int t = 0; t < tabs[page]; ++t)
        {
          s.go(Page(page), t);
          auto f = ws.build(s, width, height);
          string id = to_string(page) + " / " + to_string(t);
          require(f.s.notice.empty(), id + "   " + f.s.notice);
          auto check = [&](Rect a)
          {
            require(a.w > 0 && a.h > 0 && a.x >= 0 && a.y >= 0 && a.x + a.w <= width && a.y + a.h <= height,
                    id + "   bounds " + to_string(a.x) + " " + to_string(a.y) + " " + to_string(a.w) + " " +
                        to_string(a.h));
          };
          for (auto& l : f.labels)
            check(l.r);
          for (auto& v : f.fields)
            check(v.r);
          for (auto& v : f.images)
            check(v.first);
          require(f.labels.size() < 500 && f.images.size() < 150, "viewport not bounded");
          s = f.s;
        }
    }
    // Minimum layout with optional controls and one-step restore visible.
    s.toggles.insert({"shapeOptions", "matchOptions", "advancedFilters"});
    string originalText("A\0B", 3);
    s["text"] = originalText;
    s.replaceText("replaced");
    auto fields = [](const Frame& f, string key)
    { return std::any_of(f.fields.begin(), f.fields.end(), [&](auto& v) { return v.key == key; }); };
    for (auto page : {Fonts, Fallback, Shaping, Unicode})
    {
      s.go(page, page == Shaping ? 1 : 0);
      auto frame = ws.build(s, 1100, 740);
      require(frame.s.notice.empty(), "expanded layout " + frame.s.notice);
      for (auto& field : frame.fields)
        require(field.r.w > 0 && field.r.x + field.r.w <= 1100 && field.r.y + field.r.h <= 740,
                "advanced input bounds");
      require(fields(frame, "text") && fields(frame, "size") == (page != Unicode), "shared inputs");
    }
    s.go(Unicode, 1);
    s["char"] = "U+1F600";
    auto f = ws.build(s, 1380, 870);
    require(f.s.cp == 0x1f600, "lookup");
    s = f.s;
    auto follow = [](Frame& f, State& s, const string& button)
    {
      auto it = std::find_if(f.hits.begin(), f.hits.end(), [&](auto& h) { return h.tip == button; });
      require(it != f.hits.end(), "Missing " + button);
      it->action(s);
    };
    require(!fields(f, "text") && !fields(f, "size") && !fields(f, "lang"), "browser inputs");
    s.go(Unicode, BuilderTab);
    auto builder = ws.build(s, 1380, 870);
    follow(builder, s, "Restore the previous test text");
    require(s["text"] == originalText && !s.previousText, "restore NUL");
    s["text"] = "office";
    const auto original = s["text"];
    s.toggles.insert("byId");
    s["glyphBlock"] = "Hangul";
    follow(f, s, "Supporting fonts  →");
    require(s.page == Fonts && s["contains"] == "U+1F600" && s["text"] == original && !s.on("byId") &&
                s["glyphBlock"].empty(),
            "handoff");
    f = ws.build(s, 1380, 870);
    s = f.s;
    require(!s.supportError.empty() || (s.glyphCp == 0x1f600 && s.gid > 0), "cmap handoff");
    require(f.report().find("Copy visible results") == string::npos, "skip controls");
    require(!fields(f, "text") && fields(f, "size"), "glyph inputs");
    for (auto page : {Fonts, Fallback, Shaping})
    {
      State single;
      single.go(page);
      single["lang"] = "ko_KR";
      auto pageFrame = ws.build(single, 1100, 740);
      follow(pageFrame, single, "Choose language");
      auto picker = ws.build(single, 1100, 740);
      require(picker.choiceHit >= 0 && picker.hits[picker.choiceHit].tip.find("System Default") == 0 &&
                  picker.choiceKey(single, "Return", false) && single["lang"].empty(),
              "system default clears language");
      follow(pageFrame, single, "Choose language");
      single["choice"] = "Serbian";
      require(ws.build(single, 1100, 740).choiceKey(single, "Return", false) && single["lang"] == "sr-Cyrl",
              "shared language search");
    }
    s.go(Fallback);
    f = ws.build(s, 1380, 870);
    s = f.s;
    follow(f, s, "Open best  →");
    require(s.page == Fonts && s.fontId == ws.matched.best.id(), "best face");
    s.go(Fonts);
    s["fg"] = "invalid";
    auto invalid = ws.build(s, 1380, 870);
    require(!invalid.s.notice.empty(), "preview color validation");
    s = invalid.s;
    s["path"] = "/nonexistent";
    follow(invalid, s, "Shape  →");
    auto result = ws.build(s, 1380, 870);
    require(!s.pinned() && result.s.notice.empty() && !result.images.empty(),
            "explicit Shape target and color isolation");
    s.go(Shaping, 1);
    s["lang"] = "en";
    s["features"] = "liga=0";
    s["direction"] = "ltr";
    auto comparison = ws.build(s, 1380, 870);
    follow(comparison, s, "Copy A to B");
    comparison = ws.build(s, 1380, 870);
    require(s["features"] == s["featuresB"] && s["lang"] == s["langB"] && comparison.images.size() == 2 &&
                comparison.images[0].second == comparison.images[1].second,
            "copy A to B shares the same preview");
    auto loads = profile::stats.loads;
    require(ws.build(s, 1380, 870).images == comparison.images && profile::stats.loads == loads,
            "unchanged comparison reuses both previews");
    require(ws.build(s, 1100, 740).images.front().second != comparison.images.front().second,
            "resize updates preview dimensions");
    {
      auto saved = s;
      s["features"] = "kern=1,liga[1:3]=0,clig=0";
      s["featuresB"] = "-liga,mark=0";
      s["langB"] = "ko_kr";
      auto click = [&](const string& name)
      {
        auto menu = ws.build(s, 1100, 740);
        s = menu.s;
        follow(menu, s, name);
      };
      click("Presets");
      auto calls = profile::stats.hbCalls;
      click("Combining marks");
      require(profile::stats.hbCalls == calls && s["text"] == "a\u0301 e\u0308 n\u0303    á ë ñ" &&
                  s["featuresB"] == "-liga,mark=0" && s["langB"] == "ko_kr" && s.tab[Shaping] == 1,
              "text-only sample keeps comparison options and NFD");
      click("Presets");
      click("Compare A / B");
      click("Ligature");
      require(s["features"] == "kern=1,clig=0,liga=1" && s["featuresB"] == "mark=0,liga=0" &&
                  s["langB"] == "ko_kr",
              "replace only the requested feature");
      click("Presets");
      click("Compare A / B");
      click("Cyrillic regional");
      require(s["lang"] == "ru-RU" && s["langB"] == "bg-BG" && s["featuresB"] == "mark=0,liga=0" &&
                  s["direction"] == "ltr" && s["compare"] == saved["compare"],
              "language-only A/B options");
      click("Choose language B");
      s["choice"] = "Serbian";
      auto picker = ws.build(s, 1100, 740);
      require(picker.choiceKey(s, "Return", false) && s.choice.empty() && s["langB"] == "sr-Cyrl" &&
                  s["lang"] == "ru-RU",
              "one language per side");
      s = saved;
    }
    s["axes"] = "wght=550";
    follow(comparison, s, "Use the currently selected face even after changing fonts");
    require(s.pinned() && s["pinAxes"] == "wght=550", "pin axes");
    follow(comparison, s, "Reset options");
    require(s["axes"] == "wght=550" && !s.pinned(), "reset isolation");
    s["axes"].clear();
    s.go(Shaping);
    s["path"] = "/nonexistent";
    require(!ws.build(s, 1380, 870).s.notice.empty(), "missing face");
    s["path"] = "";
    s["level"] = "3";
    require(!ws.build(s, 1380, 870).s.notice.empty(), "bad cluster level");
    s["level"] = "";
    s["text"] = "";
    require(ws.build(s, 1380, 870).s.notice.empty(), "empty text");
    s.go(Unicode);
    s["text"] = string(50000, 'a');
    auto longFrame = ws.build(s, 1380, 870);
    require(ws.analysis.clusters.size() == 50000 && longFrame.labels.size() < 300 && ws.analysis.bidi.empty(),
            "long string");
    s.stringSection = Runs;
    ws.build(s, 1380, 870);
    require(!ws.analysis.bidi.empty(), "deferred bidi");
    s.stringSection = Normalization;
    require(ws.build(s, 1100, 740).s.notice.empty(), "normalization");
  }
  FcFini();
  std::cout << "Page layouts and transitions passed\n";
}
