// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "scale.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numeric>
using namespace explorer;
using Clock = std::chrono::steady_clock;
volatile size_t sink;
template <class Fn> void measure(string label, int n, Fn fn)
{
  std::vector<double> times;
  for (int i = 0; i < n; i++)
  {
    auto t = Clock::now();
    sink = fn(i);
    times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - t).count());
  }
  sort(times.begin(), times.end());
  auto pct = [&](double p) { return times[ceil(n * p) - 1]; };
  std::cout << label << " " << n << " " << std::accumulate(times.begin(), times.end(), 0.) / n << " " << pct(.5)
            << " " << pct(.95) << " " << pct(.99) << " " << times.back() << " " << sink << std::endl;
}
void scalability();
int main()
{
  Workspace ws;
  auto& fonts = ws.catalog.fonts;
  auto cjk = std::find_if(fonts.begin(), fonts.end(),
                          [](auto& f) { return f.family.find("Noto Sans CJK") != string::npos; });
  if (cjk == fonts.end())
  {
    std::cerr << "Noto Sans CJK is required for this benchmark.\n";
    return 1;
  }
  std::cout << "Test face " << cjk->title() << ", count " << fonts.size()
            << "\ncase n mean_ms median p95 p99 max last\n";
  measure("catalog", 40, [&](int) { return Catalog(ws.system.get()).fonts.size(); });
  measure("search", 200,
          [&](int i)
          {
            Filter q;
            q.search = i % 2 ? "noto" : "sans";
            return ws.catalog.find(q).size();
          });
  measure("coverage", 200,
          [&](int i)
          {
            Filter q;
            q.character = i % 2 ? "骨" : "😀";
            return ws.catalog.find(q).size();
          });
  measure("code", 200, [&](int) { return characters("U+1F600", "", "", "", false).size(); });
  measure("names", 40,
          [&](int i) { return characters(i % 2 ? "smiling" : "letter a", "", "", "", false).size(); });
  measure("block", 30, [&](int) { return characters("", "basic latin", "", "", false).size(); });
  measure("fallback", 80,
          [&](int i)
          {
            Request q;
            q.language = i % 2 ? "ko" : "ja";
            q.family = "sans-serif";
            return match(ws.system.get(), q).sorted.size();
          });
  measure("face", 100, [&](int) { return Face(*cjk, 32).pixels(); });
  Face face(*cjk, 32);
  measure("cmap", 60, [&](int) { return face.cmap().size(); });
  measure("metadata", 60, [&](int) { return face.details(*cjk).size(); });
  measure("shape", 200,
          [&](int) { return face.shape("The quick brown fox jumps over the lazy dog. 骨", {}).glyphs.size(); });
  measure("bitmap", 200, [&](int i) { return glyphImage(face, 10000 + i, 66, 47, {}).data.size(); });
  State s;
  s.fontId = cjk->id();
  auto draw = [&](int i, string key)
  {
    s.first[key] = i;
    auto f = ws.build(s, 1380, 870);
    s = f.s;
    if (!s.notice.empty())
      throw std::runtime_error(s.notice);
    if (i == 0)
      std::cout << "  " << key << " plates=" << f.plates.size() << " labels=" << f.labels.size()
                << " images=" << f.images.size() << " fields=" << f.fields.size() << std::endl;
    return f.labels.size();
  };
  auto scroll = [&](Page p, int tab, string key, int n = 100)
  {
    s.go(p, tab);
    if (key == "clusters")
      s.stringSection = Runs;
    draw(0, key);
    measure(key, n, [&](int i) { return draw(i + 1, key); });
  };
  scroll(Fonts, 0, "fonts");
  scroll(Fonts, GlyphsTab, "glyphs");
  scroll(Unicode, 1, "characters");
  s["emoji"] = "face";
  scroll(Unicode, EmojiTab, "emoji");
  scroll(Fallback, 0, "candidates");
  s["text"] = string(10000, 'a');
  scroll(Unicode, StringTab, "clusters", 35);
  scroll(Shaping, 0, "output", 35);
  scalability();
}

void scalability()
{
  for (auto& [dataset, count] : std::vector<std::pair<string, int>>{{"fonts", 1000},
                                                                    {"fonts", 5000},
                                                                    {"fonts", 10000},
                                                                    {"glyphs", 1000},
                                                                    {"glyphs", 10000},
                                                                    {"glyphs", 0},
                                                                    {"unicode", 0},
                                                                    {"unicode", 1},
                                                                    {"emoji", 0}})
  {
    Workspace w;
    State state;
    test::seed(w, state, dataset, count);
    if (dataset == "fonts")
    {
      measure("filter" + to_string(count), 200,
              [&](int i)
              {
                Filter filter;
                filter.search = i % 2 ? "specimen 100" : "specimen 102";
                return w.catalog.find(filter).size();
              });
    }
    string key = dataset == "unicode" ? "characterGrid" : dataset == "emoji" ? "emojiGrid" : dataset;
    auto frame = w.build(state, 1380, 870);
    for (auto& sc : frame.scrolls)
      if (sc.key == key)
      {
        int items = dataset == "unicode"  ? w.unicodeResults.size()
                    : dataset == "glyphs" ? int(w.cells.size())
                    : dataset == "emoji"  ? int(w.emojiHits.size())
                                          : count;
        std::cout << "rows " << sc.maximum + sc.count << " labels " << frame.labels.size() << " plates "
                  << frame.plates.size() << " images " << frame.images.size() << "\n";
        measure(dataset + to_string(items), 100,
                [&](int i)
                {
                  state.first[key] = i % 2 ? sc.maximum - i / 2 : i / 2;
                  auto f = w.build(state, 1380, 870);
                  if (!f.s.notice.empty())
                    throw std::runtime_error(f.s.notice);
                  return f.labels.size();
                });
      }
  }
  Workspace w;
  State state;
  size_t tested = 0, errors = 0;
  for (int pass = 1; pass <= 3; ++pass)
  {
    for (size_t n = 0; n < std::min(size_t(400), w.catalog.fonts.size()); ++n)
    {
      auto& f = w.catalog.fonts[n * w.catalog.fonts.size() / std::min(size_t(400), w.catalog.fonts.size())];
      state.chooseFont(f.id());
      state["size"] = to_string(16 + 4 * (n % 8));
      state["lang"] = n % 2 ? "ko" : "ja";
      state.first["fonts"] = n;
      auto frame = w.build(state, 1380, 870);
      ++tested;
      if (!frame.s.notice.empty())
      {
        ++errors;
        std::cerr << f.id() << " " << frame.s.notice << std::endl;
      }
    }
    std::cout << "visits " << tested << " errors " << errors << " sampleBytes " << w.samples.memory()
              << " evictions " << profile::stats.evictions;
    std::ifstream file("/proc/self/smaps_rollup");
    for (string line; std::getline(file, line);)
      if (line.find("Rss:") == 0 || line.find("Pss:") == 0)
        std::cout << " " << line;
    std::cout << std::endl;
  }
}
