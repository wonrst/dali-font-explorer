// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "matching.h"
#include <algorithm>
#include <exception>

namespace explorer
{
namespace
{
using Result = Workspace::Comparison;
using View = ComparisonView;
constexpr int rowHeight = 54;
constexpr int previewHeight = 46;
string language(const string& tag)
{
  return tag == "default" ? "" : tag;
}
std::vector<string> languages(State& s, bool configs)
{
  if (configs)
    return {"System", "Custom"};
  auto tags = split(s["compare"], ',');
  if (tags.empty())
    return tags;
  auto last = int(tags.size()) - 1;
  s.reference = std::clamp(s.reference, 0, last);
  s.langRow = std::clamp(s.langRow, 0, last);
  if (last && s.reference == s.langRow)
    s.langRow = s.reference ? 0 : 1;
  return tags;
}
string label(const string& tag)
{
  return tag.empty() || tag == "default" ? "Omitted" : tag;
}
string pairPx(int64_t x, int64_t y)
{
  return number(x / 64., 5) + ", " + number(y / 64., 5);
}
string coverage(const Font& font, const std::vector<Point>& points)
{
  if (!font.pattern)
    return "Unavailable";
  std::set<int> missing;
  string value;
  for (auto& p : points)
    if (!font.supports(p.cp) && missing.insert(p.cp).second)
      value += (value.empty() ? "" : "  ") + code(p.cp);
  return value.empty() ? "None" : value;
}
bool sameOrder(const Match& a, const Match& b)
{
  return std::equal(a.sorted.begin(), a.sorted.end(), b.sorted.begin(), b.sorted.end(),
                    [](const Font& x, const Font& y) { return x.sameFace(y); });
}
string differences(const Result& a, const Result& b, const std::vector<Point>& points)
{
  if (!a.match.best.pattern || !a.error.empty())
    return "Reference unavailable";
  bool face = !a.match.best.sameFace(b.match.best);
  auto same = [&](auto equal)
  {
    return std::equal(a.shape.glyphs.begin(), a.shape.glyphs.end(), b.shape.glyphs.begin(),
                      b.shape.glyphs.end(), equal);
  };
  string text;
  auto add = [&](const string& flag) { text += (text.empty() ? "" : "  ·  ") + flag; };
  if (face)
    add("Face");
  if (!sameOrder(a.match, b.match))
    add("Order");
  if (!same([face](auto& x, auto& y)
            { return (face || x.id == y.id) && x.cluster == y.cluster && x.flags == y.flags; }))
    add("Shaping");
  if (!same([](auto& x, auto& y)
            { return std::tie(x.ax, x.ay, x.dx, x.dy) == std::tie(y.ax, y.ay, y.dx, y.dy); }))
    add("Metrics");
  if (std::any_of(points.begin(), points.end(),
                  [&](auto& p) { return a.match.best.supports(p.cp) != b.match.best.supports(p.cp); }))
    add("Coverage");
  return text.empty() ? "No difference" : text;
}
size_t matchBytes(const Match& m)
{
  size_t bytes = sizeof(Result) + m.sorted.capacity() * sizeof(Font);
  for (auto& font : m.sorted)
    bytes += font.family.capacity() + font.style.capacity() + font.file.capacity() + font.format.capacity() +
             font.variations.capacity();
  for (auto& stage : m.stages)
    for (auto& [name, values] : stage.fields)
    {
      bytes += sizeof(PatternValues) + name.capacity() + values.capacity() * sizeof(PatternValue);
      for (auto& v : values)
        bytes += v.text.capacity();
    }
  return bytes;
}
} // namespace

std::shared_ptr<Workspace::Comparison> Workspace::evaluate(const Request& req, const string& path,
                                                           int previewWidth)
{
  auto key = matchKeyFor(path, req);
  auto it = comparisons.find(key);
  auto result = it == comparisons.end() ? std::make_shared<Comparison>() : it->second;
  auto& c = *result;
  if (it == comparisons.end())
    c.match = match(path.empty() ? system.get() : custom.get(), req);
  else
    ++profile::stats.matchHits;

  bool reshape = c.shape.direction.empty() || c.text != req.text;
  if (c.match.best.pattern && (reshape || (previewWidth && (!c.preview || c.preview->w != previewWidth))))
  {
    profile::checkpoint();
    try
    {
      Face face(c.match.best, req.pixels);
      if (reshape)
      {
        Params p;
        p.language = req.language;
        auto shape = face.shape(req.text, p);
        c.text = req.text;
        c.shape = std::move(shape);
        c.boundaries = std::vector<unsigned>();
        c.preview.reset();
      }
      if (previewWidth)
        c.preview = std::make_shared<Image>(render(face, c.shape, previewWidth, previewHeight, {}));
      c.error.clear();
    }
    catch (const std::exception& e)
    {
      c.error = e.what();
      c.preview.reset();
    }
  }
  else if (it != comparisons.end())
    return result;

  // Charge the active text, glyphs and preview to the existing comparison budget.
  if (it != comparisons.end())
  {
    comparisonBytes -= c.bytes;
    comparisons.erase(it);
  }
  c.bytes =
      key.capacity() + matchBytes(c.match) + c.text.capacity() + c.shape.glyphs.capacity() * sizeof(Glyph) +
      (c.shape.glyphs.size() + 1) * sizeof(unsigned) +
      (c.preview ? c.preview->data.capacity() * sizeof(Rgba) + c.preview->bands.capacity() * sizeof(Band) : 0);
  constexpr size_t limit = 12 * 1024 * 1024;
  if (c.bytes <= limit && c.error.empty() && (!c.preview || !c.preview->retryable()))
  {
    // Keep rows already held by this frame so closing a picker can reuse them.
    while (comparisons.size() >= 12 || comparisonBytes + c.bytes > limit)
    {
      auto unused = std::find_if(comparisons.begin(), comparisons.end(),
                                 [](const auto& entry) { return entry.second.use_count() == 1; });
      if (unused == comparisons.end())
        return result;
      comparisonBytes -= unused->second->bytes;
      comparisons.erase(unused);
    }
    comparisons.emplace(std::move(key), result);
    comparisonBytes += c.bytes;
  }
  return result;
}

namespace
{
struct Pair
{
  const string& left;
  const string& right;
  Result& a;
  Result& b;
  bool configs;
};
void matchDetails(Frame& f, Rect r, const Pair& pair, const Request& req, const std::vector<Point>& points)
{
  auto data = [&](const Result& c, const string& tag)
  {
    auto& m = c.match;
    auto& best = m.best;
    string request = pair.configs ? req.language : language(tag);
    string input = request.empty() ? (tag == "default" ? "default  (omitted)" : "Omitted") : request;
    string traits = "—";
    if (best.pattern)
      traits =
          best.attribute(FC_WEIGHT) + "  /  " + best.attribute(FC_WIDTH) + "  /  " + best.attribute(FC_SLANT);
    auto& pattern = m.stages[1];
    return Rows{
        {"Best match", best.pattern ? best.title() : "No match"},
        {"File", best.pattern ? best.file : "—"},
        {"Face index",
         best.pattern ? to_string(best.index) + (best.variations.empty() ? "" : "   " + best.variations) : "—"},
        {"Uncovered (FC)", coverage(best, points)},
        {"Language input", input},
        {"Request lang", m.stages[0].text(FC_LANG)},
        {"Substituted lang", pattern.text(FC_LANG)},
        {"HB language", c.shape.language.empty() ? "—" : c.shape.language},
        {"Weight / width / slant", traits},
        {"HB output", best.pattern && c.error.empty() ? to_string(c.shape.glyphs.size()) + " glyphs   /   " +
                                                            to_string(c.shape.missing) + " missing"
                                                      : "—"}};
  };
  auto a = data(pair.a, pair.left), b = data(pair.b, pair.right);
  auto& familiesA = pair.a.match.stages[1].values(FC_FAMILY);
  auto& familiesB = pair.b.match.stages[1].values(FC_FAMILY);
  bool ranked = sameOrder(pair.a.match, pair.b.match);
  size_t pos = pair.configs ? 0 : a.size();
  auto add = [&](Rows& rows, const Result& c, size_t count)
  {
    rows.insert(rows.begin() + pos, {{"Family priority", to_string(count) + " families"},
                                     {"Candidate order", to_string(c.match.sorted.size()) + " candidates"}});
  };
  add(a, pair.a, familiesA.size());
  add(b, pair.b, familiesB.size());
  if (pair.configs)
    for (auto key : {FC_WEIGHT, FC_WIDTH, FC_SLANT, FC_PIXEL_SIZE, FC_SIZE, FC_CHARSET})
    {
      auto& left = pair.a.match.stages[2];
      auto& right = pair.b.match.stages[2];
      if (left.values(key) != right.values(key))
      {
        string title = string("After defaults • ") + key;
        a.emplace_back(title, left.text(key));
        b.emplace_back(title,
                       right.text(key) + "    /    " + propertyChange(left.values(key), right.values(key)));
      }
    }
  int labelWidth = 166, col = (r.w - labelWidth - 12) / 2;
  f.text({r.x + labelWidth, r.y, col - 8, 25}, label(pair.left), 13, accent, true);
  f.text({r.x + labelWidth + col, r.y, col - 8, 25}, label(pair.right), 13, blue, true);
  r.y += 26;
  r.h -= 26;
  int visible = r.h / 28;
  int first = f.scroll(r, pair.configs ? "configMatch" : "languageMatch", a.size(), visible);
  for (int i = first; i < std::min(first + visible, int(a.size())); ++i)
  {
    int y = r.y + (i - first) * 28;
    f.box({r.x, y + 27, r.w - 12, 1}, line);
    f.text({r.x + 5, y, labelWidth - 6, 27}, a[i].first, 13, dim);
    for (int j = 0; j < 2; ++j)
    {
      string text = j ? b[i].second : a[i].second;
      Rect area{r.x + labelWidth + col * j, y, col - 12, 27};
      bool changed = a[i].second != b[i].second;
      if (size_t(i) == pos)
      {
        changed = familiesA != familiesB;
        if (j)
          text += "    /    " + propertyChange(familiesA, familiesB);
      }
      if (size_t(i) == pos + 1)
      {
        changed = !ranked;
        if (j)
          text += ranked ? "    /    Unchanged" : "    /    Changed";
      }
      f.text(area, text, 13, j && changed ? blue : fg);
      if (size_t(i) == pos)
        text += "\n" + (j ? pair.b : pair.a).match.stages[1].text(FC_FAMILY);
      f.inspect(area, a[i].first, label(j ? pair.right : pair.left) + "    /    " + a[i].first + "\n" + text);
    }
  }
}

string glyph(Result& c, size_t index)
{
  // HarfBuzz outputs glyphs in visual order. Clusters delimit logical UTF-8
  // ranges, including ligatures and several glyphs sharing one input span.
  if (c.boundaries.empty())
  {
    c.boundaries.reserve(c.shape.glyphs.size() + 1);
    for (auto& g : c.shape.glyphs)
      c.boundaries.push_back(g.cluster);
    c.boundaries.push_back(c.text.size());
    std::sort(c.boundaries.begin(), c.boundaries.end());
  }
  auto& g = c.shape.glyphs[index];
  auto end = std::upper_bound(c.boundaries.begin(), c.boundaries.end(), g.cluster);
  unsigned limit = end == c.boundaries.end() ? c.text.size() : *end;
  auto input = c.text.substr(g.cluster, limit - g.cluster);
  if (input == " ")
    input = "[SPACE]";
  return string(g.id ? "#" : "Missing #") + to_string(g.id) + "    [" + to_string(g.cluster) + ", " +
         to_string(limit) + ")    " + pairPx(g.ax, g.ay) + "    /    " + pairPx(g.dx, g.dy) + "    " + input;
}

void glyphs(Frame& f, Rect r, const Pair& p)
{
  int col = (r.w - 12) / 2;
  bool same = p.a.match.best.sameFace(p.b.match.best);
  f.text({r.x, r.y, r.w, 24},
         same ? "Output order    /    GID   [UTF-8 bytes)   advance x,y   /   offset x,y (px)   input"
              : "Different faces • IDs are local    /    GID   [UTF-8 bytes)   advance x,y   /   offset x,y "
                "(px)   input",
         13, dim);
  auto& left = p.a.shape.glyphs;
  auto& right = p.b.shape.glyphs;
  bool aligned = same && std::equal(left.begin(), left.end(), right.begin(), right.end(),
                                    [](auto& a, auto& b) { return a.cluster == b.cluster; });
  int n = std::max(left.size(), right.size());
  r.y += 51;
  r.h -= 51;
  int count = r.h / 26;
  int first = f.scroll(r, p.configs ? "configGlyphs" : "languageGlyphs", n, count);
  for (int j = 0; j < 2; ++j)
  {
    auto& c = j ? p.b : p.a;
    int x = r.x + j * col;
    string caption = label(j ? p.right : p.left) + "    /    " + to_string(c.shape.glyphs.size()) +
                     " glyphs    " + c.shape.direction + "    " + c.shape.language + "    /    " +
                     to_string(c.shape.missing) + " missing";
    f.text({x + 6, r.y - 27, col - 14, 26}, caption, 13, j ? blue : accent, true);
    for (int i = first; i < std::min(int(c.shape.glyphs.size()), first + count); ++i)
    {
      Rect area{x + 6, r.y + (i - first) * 26, col - 12, 25};
      string value = glyph(c, i);
      bool changed = aligned && j && value != glyph(p.a, i);
      if (changed)
        f.box(area, selected, 3);
      f.text(area, value, 13, !c.shape.glyphs[i].id ? warning : changed ? accent : fg);
      f.inspect(area, "Output " + to_string(i + 1), caption + "\n" + value);
    }
  }
}

void candidates(Frame& f, Rect r, const Pair& pair)
{
  auto& a = pair.a.match.sorted;
  auto& b = pair.b.match.sorted;
  auto ranks = compareRanks(a, b, [](auto& font) { return font.id(); });
  string key = pair.configs ? "configOrder" : "order";
  string toggle = pair.configs ? "configAll" : "languageAll";
  bool all = f.s.on(toggle);
  std::vector<int> indices;
  int n = std::max(a.size(), b.size());
  for (int i = 0; i < n; ++i)
    if (all || i >= int(ranks.next.size()) || ranks.next[i] != i + 1)
      indices.push_back(i);
  f.btn({r.x + r.w - 125, r.y, 125, 27}, all ? "Changes only" : "All ranks",
        [key, toggle](State& s)
        {
          if (!s.toggles.erase(toggle))
            s.toggles.insert(toggle);
          s.first[key] = 0;
        });
  int col = (r.w - 67) / 2;
  f.text({r.x, r.y, 52, 27}, "Rank", 13, dim);
  f.text({r.x + 54, r.y, col - 5, 27}, label(pair.left) + "    /    " + to_string(a.size()) + " candidates", 14,
         accent, true);
  f.text({r.x + 54 + col, r.y, col - 135, 27},
         label(pair.right) + "    /    " + to_string(b.size()) + " candidates", 14, blue, true);
  r.y += 33;
  r.h -= 33;
  if (indices.empty())
  {
    f.text({r.x, r.y, r.w, 30}, n ? "Identical candidate order" : "No candidates", 14, dim);
    return;
  }
  int count = r.h / 29, first = f.scroll(r, key, indices.size(), count);
  for (int row = first; row < std::min(int(indices.size()), first + count); ++row)
  {
    int i = indices[row], y = r.y + (row - first) * 29;
    f.text({r.x, y, 48, 28}, to_string(i + 1), 13, dim);
    for (int j = 0; j < 2; ++j)
    {
      auto& list = j ? b : a;
      int x = r.x + 54 + col * j;
      if (i >= int(list.size()))
      {
        f.text({x, y, col - 10, 28}, "—", 13, dim);
        continue;
      }
      auto& font = list[i];
      int rank = (j ? ranks.previous : ranks.next)[i];
      string note =
          rank ? (rank == i + 1 ? "" : (j ? "From " : "To ") + to_string(rank)) : (j ? "Added" : "Removed");
      f.text({x, y, col - 98, 28}, font.title() + "   #" + to_string(font.index), 13, fg);
      f.text({x + col - 96, y, 91, 28}, note, 13, rank ? blue : warning, true);
      f.inspect({x, y, col - 5, 28}, "Rank " + to_string(i + 1), identity(font));
    }
  }
}

void priority(Frame& f, Rect r, const Pair& pair)
{
  auto& left = pair.a.match.stages[1];
  auto& right = pair.b.match.stages[1];
  auto& a = left.values(FC_FAMILY);
  auto& b = right.values(FC_FAMILY);
  int col = (r.w - 16) / 2;
  for (int j = 0; j < 2; ++j)
  {
    int x = r.x + j * col;
    Rect header{x, r.y, col - 9, 29};
    string title = (j ? "Custom" : "System") + string("   /   ") + to_string(j ? b.size() : a.size()) +
                   " families   •   lang  " + (j ? right : left).text(FC_LANG);
    f.text(header, title, 14, j ? blue : accent, true);
    f.inspect(header, "Substituted language", title);
  }
  r.y += 32;
  r.h -= 32;
  int n = std::max(a.size(), b.size()), count = r.h / 27;
  int first = f.scroll(r, "priority", n, count);
  for (int i = first; i < std::min(n, first + count); ++i)
    for (int j = 0; j < 2; ++j)
    {
      auto& values = j ? b : a;
      if (i >= int(values.size()))
        continue;
      Rect area{r.x + j * col, r.y + (i - first) * 27, col - 9, 26};
      string value = to_string(i + 1) + ".    " + valueInfo(values[i]);
      bool changed = i >= int(std::min(a.size(), b.size())) || !(a[i] == b[i]);
      f.text(area, value, 13, changed ? fg : dim);
      f.inspect(area, "Family priority", value);
    }
}

void detail(Frame& f, Rect r, const Pair& pair, const Request& req, const std::vector<Point>& points)
{
  bool configs = pair.configs;
  auto view = configs ? f.s.configView : f.s.languageView;
  int x = r.x;
  auto option = [&](View target, const string& title, int width)
  {
    f.btn(
        {x, r.y, width, 31}, title,
        [configs, target](State& s) { (configs ? s.configView : s.languageView) = target; }, target == view);
    x += width + 6;
  };
  option(View::Match, "Font match", 111);
  if (configs)
    option(View::Priority, "Family priority", 132);
  option(View::Glyphs, "Glyphs", 83);
  option(View::Candidates, "Candidate order", 143);
  Rect heading{x + 9, r.y, r.x + r.w - x - 142, 31};
  auto title = label(pair.left) + "   vs   " + label(pair.right);
  f.text(heading, title, 14, fg, true);
  f.inspect(heading, "Comparison", title);
  reportButton(f, {r.x + r.w - 123, r.y, 123, 31});
  r.y += 41;
  r.h -= 41;
  if (view == View::Match)
    matchDetails(f, r, pair, req, points);
  else if (view == View::Priority)
    priority(f, r, pair);
  else if (view == View::Candidates)
    candidates(f, r, pair);
  else if (!pair.a.match.best.pattern || !pair.b.match.best.pattern || !pair.a.error.empty() ||
           !pair.b.error.empty())
    f.text({r.x, r.y, r.w, 32}, "Both sides need a matched face and a shaped result.", 14, warning);
  else
    glyphs(f, r, pair);
}
string defaults()
{
  string fc;
  for (auto& lang : paths(FcStrListCreate(FcGetDefaultLangs())))
    fc += (fc.empty() ? "" : ", ") + lang;
  auto hb = hb_language_to_string(hb_language_get_default());
  return "Defaults    Fontconfig " + fc + "    /    HarfBuzz " + (hb ? hb : "—");
}
void overview(Frame& f, Rect r, const std::vector<string>& tags, int ref, int selectedIndex, bool configs,
              int start, const std::vector<std::shared_ptr<Result>>& results, const Result& reference,
              const std::vector<Point>& points, int previewWidth)
{
  int x = r.x, y = r.y, w = r.w - 12;
  int font = x + (configs ? 105 : 146);
  int preview = font + std::clamp((w - 86) / 4, 190, 395);
  int advance = preview + previewWidth + 14;
  int changes = advance + 116;
  auto header = [&](int at, int right, const string& title)
  { f.text({at, y, right - at - 4, 28}, title, 13, dim, true); };
  header(x + 9, font, configs ? "Source" : "Language");
  header(font, preview, "Best match");
  header(preview, advance, "Raw preview  ·  one face");
  header(advance, changes, "Advance");
  header(changes, x + w, "Changes vs " + label(tags[ref]));
  y += 30;
  for (size_t k = 0; k < results.size(); ++k)
  {
    int i = start + int(k);
    auto& c = *results[k];
    auto& best = c.match.best;
    bool base = i == ref, chosen = !configs && i == selectedIndex && !base;
    Rect row{x, y, w, rowHeight - 3};
    f.box(row, chosen ? selected : panel, 5);
    if (chosen)
      f.box({x, y + 6, 3, row.h - 12}, accent, 1);
    string tag = label(tags[i]);
    f.text({x + 9, y, configs ? 93 : 74, row.h}, tag, 14, base ? accent : fg, true);
    if (!configs)
    {
      f.hit(
          row,
          [i](State& s)
          {
            if (i != s.reference && i != s.langRow)
            {
              s.langRow = i;
              s.resetComparison(false);
            }
          },
          tag + "    /    " + (best.pattern ? identity(best) : "No match"));
      if (!base)
        f.btn(
            {x + 83, y + 11, 54, 28}, "Ref",
            [i](State& s)
            {
              if (i == s.langRow)
                s.langRow = s.reference;
              s.reference = i;
              s.resetComparison(false);
            },
            false, "Use " + tag + " as reference");
    }
    if (!best.pattern)
      f.text({font, y, x + w - font - 10, row.h}, "No match", 14, warning, true);
    else
    {
      f.text({font, y, preview - font - 7, 26}, best.family, 14, fg, true);
      f.text({font, y + 25, preview - font - 7, 23}, "Face #" + to_string(best.index) + "    " + best.style, 13,
             dim);
      if (configs)
        f.inspect({font, y, preview - font - 7, row.h}, "Best match", identity(best));
      if (!c.error.empty() || !c.preview || c.preview->status != RasterStatus::Ready)
      {
        Rect area{preview, y, x + w - preview - 8, row.h};
        auto error = c.error.empty() ? (c.preview ? c.preview->issue() : "Preview unavailable") : c.error;
        f.text(area, error, 14, warning);
        f.inspect(area, "Analysis error", error);
      }
      else
      {
        f.images.emplace_back(Rect{preview, y + 2, previewWidth, previewHeight}, c.preview);
        f.text({advance, y, 114, 26}, number(c.shape.x / 64., 4) + " px", 13, fg, true);
        f.text({advance, y + 25, 114, 23}, to_string(c.shape.missing) + " missing", 13,
               c.shape.missing ? warning : dim);
        string diff = base ? "Reference" : differences(reference, c, points);
        string second;
        if (!base && reference.match.best.pattern && reference.error.empty())
        {
          auto delta = c.shape.x - reference.shape.x;
          if (delta)
            second = "Δ " + number(delta / 64., 4) + " px";
          if (configs && reference.match.stages[1].values(FC_FAMILY) != c.match.stages[1].values(FC_FAMILY))
          {
            if (diff == "No difference")
              diff = "Family priority";
            else
              second += "   Family priority";
          }
        }
        if (diff.size() > 25 && changes + 260 > x + w)
        {
          const string separator = "  ·  ";
          auto split = diff.find(separator, 10);
          if (split != string::npos)
          {
            second = diff.substr(split + separator.size());
            diff.resize(split);
          }
        }
        f.text({changes, y, x + w - changes - 5, second.empty() ? row.h : 26}, diff, 13,
               base                      ? accent
               : diff == "No difference" ? dim
                                         : blue,
               true);
        if (!second.empty())
          f.text({changes, y + 25, x + w - changes - 5, 23}, second, 12, dim);
      }
    }
    y += rowHeight;
  }
}
} // namespace

void Workspace::compare(Frame& f, Rect r, Request req, bool configs)
{
  auto& s = f.s;
  auto tags = languages(s, configs);
  if (tags.empty())
  {
    f.text({r.x, r.y, r.w, 34}, "Enter comma-separated tags. Use default to omit the language.", 14, dim);
    return;
  }
  int ref = configs ? 0 : s.reference, target = configs ? 1 : s.langRow;
  f.conditions += "Reference   " + tags[ref] + "    Compare   " + tags[target] + "\n";
  if (!configs)
  {
    Rect hint{r.x, r.y, r.w, 25};
    string text =
        "Select a row to compare. Ref sets the reference.    default = omit lang    /    " + defaults();
    f.text(hint, text, 13, dim);
    f.inspect(hint, "Language requests",
              text + "\nComma-separated entries keep their original spelling, including duplicates.");
    r.y += 28;
    r.h -= 28;
  }
  int shown = std::min({int(tags.size()), 9, std::max(1, (r.h - 180) / rowHeight)});
  int first =
      configs ? 0 : f.scroll({r.x, r.y + 30, r.w, shown * rowHeight}, "languageRows", tags.size(), shown);
  int previewWidth = std::clamp(r.w - 710, 238, r.w * 2 / 5);
  auto run = [&](int i)
  {
    if (!configs)
      req.language = language(tags[i]);
    const string path = configs ? (i ? customPath : "") : s.configPath;
    return evaluate(req, path, i >= first && i < first + shown ? previewWidth : 0);
  };
  auto a = run(ref);
  auto b = target == ref ? a : run(target);
  std::vector<std::shared_ptr<Result>> results;
  for (int i = first; i < first + shown; ++i)
    results.push_back(i == ref ? a : i == target ? b : run(i));
  auto points = decode(req.text);
  overview(f, r, tags, ref, target, configs, first, results, *a, points, previewWidth);
  int height = 30 + shown * rowHeight + 9;
  detail(f, {r.x, r.y + height, r.w, r.h - height}, {tags[ref], tags[target], *a, *b, configs}, req, points);
}

void Workspace::analysisReport(Frame& f)
{
  auto& s = f.s;
  auto req = matchRequest(f);
  bool configs = s.page == Configuration;
  string report = "Family   " + req.family + "\nWeight / width / slant   " + to_string(req.weight) + " / " +
                  to_string(req.width) + " / " + to_string(req.slant) + "\nSize   " + to_string(req.pixels) +
                  " px\nCharset   " + (req.charset ? "on" : "off") + "    Trim   " + (req.trim ? "on" : "off") +
                  "\nText   " + req.text + "\n";
  if (!configs && s.tab[Fallback] == 1)
  {
    report += "Pipeline    /    " + (s.configPath.empty() ? string("System") : s.configPath) +
              "\nInput language   " + (req.language.empty() ? "Omitted" : req.language) + "\n";
    if (matchKeyFor(s.configPath, req) == matchKey)
      report += patternReport(matched);
    else
      report += patternReport(match(current(s), req));
  }
  else
  {
    auto tags = languages(s, configs);
    if (tags.empty())
      return;
    if (!configs)
      report += "Language list   " + s["compare"] + "\n" + defaults() + "\n";
    auto points = decode(req.text);
    for (int i : {configs ? 0 : s.reference, configs ? 1 : s.langRow})
    {
      if (!configs)
        req.language = language(tags[i]);
      auto path = configs ? (i ? customPath : string{}) : s.configPath;
      auto c = evaluate(req, path, 0);
      report += "\n" + label(tags[i]) + "    /    " + (path.empty() ? "System" : path) + "\nInput language   " +
                (req.language.empty() ? "Omitted" : req.language) + "\n" + patternReport(c->match);
      if (c->match.best.pattern && c->error.empty())
      {
        auto& shape = c->shape;
        report += "\nUncovered (FC)   " + coverage(c->match.best, points) + "\nHarfBuzz   " + shape.language +
                  "   " + shape.direction + "    /    " + to_string(shape.glyphs.size()) + " glyphs    /    " +
                  to_string(shape.missing) + " missing    /    advance " + pairPx(shape.x, shape.y) +
                  "\nGID   [UTF-8 bytes)   advance x,y   /   offset x,y (px)   input\n";
        for (size_t j = 0; j < shape.glyphs.size(); ++j)
          report += glyph(*c, j) + "\n";
      }
      else
        report += c->error + "\n";
      report += "\nFcFontSort candidates\n";
      int rank = 0;
      for (auto& font : c->match.sorted)
        report += to_string(++rank) + ". " + identity(font) + "\n";
    }
  }
  s.details = std::move(report);
}
} // namespace explorer
