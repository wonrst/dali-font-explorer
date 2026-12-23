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
    const int tabs[] = {4, 5, 6, 2, 3, 1};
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
    follow(f, s, "Supporting fonts  →");
    require(s.page == Fonts && s["contains"] == "U+1F600" && s["text"] == "😀", "handoff");
    s.go(Fallback);
    f = ws.build(s, 1380, 870);
    s = f.s;
    follow(f, s, "Open best  →");
    require(s.page == Fonts && s.fontId == ws.matched.best.id(), "best face");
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
    require(ws.analysis.clusters.size() == 50000 && longFrame.labels.size() < 300, "long string");
  }
  FcFini();
  std::cout << "42 page layouts and transitions passed\n";
}
