// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "theme.h"
#include "tiles.h"
#include "unicode/emoji.h"
#include <array>
#include <functional>
#include <optional>
#include <set>
#include <tuple>

namespace explorer
{
using std::string;
using std::to_string;
enum Page
{
  Fonts,
  Fallback,
  Unicode,
  Shaping,
  Configuration,
  Settings
};
enum FontTab
{
  PreviewTab,
  GlyphsTab,
  DetailsTab,
  SequencesTab
};
enum UnicodeTab
{
  StringTab,
  CharactersTab,
  EmojiTab,
  BuilderTab
};
enum StringSection
{
  CodePoints,
  Runs,
  Normalization
};
inline constexpr auto cjkSample = "骨 直 令 返 海 道";
inline constexpr auto cyrillicSample = "б в г д ж з и й к л п т ц ш щ ю";
inline constexpr auto defaultLanguages = "default,ko-KR,ja-JP,zh-CN,zh-TW,zh-HK,en-US";
enum class ComparisonView
{
  Match,
  Glyphs,
  Candidates,
  Priority
};
struct State
{
  Page page = Fonts;
  std::array<int, 6> tab{};
  unsigned refresh = 0, reload = 0;
  std::optional<string> loadPath;
  int reference = 0, langRow = 1;
  ComparisonView languageView = ComparisonView::Match, configView = ComparisonView::Match;
  std::map<string, string> input{{"text", "The quick brown fox jumps over the lazy dog."},
                                 {"size", "32"},
                                 {"family", "sans-serif"},
                                 {"weight", "80"},
                                 {"width", "100"},
                                 {"slant", "0"},
                                 {"compare", defaultLanguages},
                                 {"fg", "202B41"},
                                 {"bg", "FFFFFF"},
                                 {"repeat", "2"},
                                 {"featuresB", "liga=0,kern=0"}};
  std::set<string> toggles{"trim", "baseline", "grid", "outline", "visible"};
  std::map<string, int> first;
  string fontId, configPath, file, notice, copy, choice, details;
  std::shared_ptr<const string> previousText;
  unsigned foreground = 0x202b41, background = 0xffffff;
  void replaceText(const string&);
  void setLanguages(string value);
  void compareFeature(const string& tag);
  bool pinned(const string& side = {})
  {
    return !(*this)["path" + side].empty() || !(*this)["index" + side].empty();
  }
  int supporting = -1;
  string supportError;
  StringSection stringSection = CodePoints;
  int emojiIndex = 0, seqIndex = 0;
  int cp = 0x41, glyphCp = -1, gid = -1, point = 0, zoom = 100, candidate = 0;
  bool on(const string& key) const { return toggles.count(key); }
  string& operator[](const string& key) { return input[key]; }
  void reset(const string& key);
  void resetComparison(bool configs);
  int inputDelay(const string& key) const;
  void chooseFont(const string& id);
  void go(Page p, int t = 0)
  {
    page = p;
    notice.clear();
    tab[p] = t;
    if (p == Unicode && t == StringTab)
      stringSection = CodePoints;
    choice.clear();
  }
};
using Action = std::function<void(State&)>;
struct Rect
{
  int x, y, w, h;
  bool operator==(const Rect& b) const { return x == b.x && y == b.y && w == b.w && h == b.h; }
  bool contains(int a, int b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
struct Grid
{
  int columns, stride, top, rows, begin, end;
};
struct Plate
{
  Rect r;
  unsigned color;
  int radius;
  bool gradient = false;
};
struct LabelSpec
{
  Rect r;
  string value;
  int size;
  unsigned color;
  bool emphasis, center;
  bool specimen = false;
  string family, language, axes;
  int weight = 80, width = 100, slant = 0;
  bool action = false;
};
struct Field
{
  Rect r;
  string key, hint;
  bool multi;
};
struct Hit
{
  Rect r;
  Action action;
  string tip;
};
struct Scroll
{
  Rect r;
  string key;
  int maximum, count, thumbHeight;
  int thumbY(int first) const;
  int offsetAt(int top) const;
};
struct Frame
{
  State s;
  Typography type;
  profile::Stats stats;
  int w, h;
  std::vector<Plate> plates;
  std::vector<LabelSpec> labels;
  struct LabelWindow
  {
    int slot = 0, first = 0, count = 0;
  } window;
  // Only cells actually drawn with Labels, in ascending sequence order.
  std::vector<int> emojiLabels;
  int selectedRow = -1;
  Rect selectedCell{}; // row-local geometry
  void recycle(int first, int count, int labelsPerItem)
  {
    window = {int(labels.size()), first * labelsPerItem, count * labelsPerItem};
  }
  std::vector<Field> fields;
  std::vector<std::pair<Rect, std::shared_ptr<const Image>>> images;
  std::vector<Hit> hits;
  int choiceHit = -1;
  void presetButton(Rect);
  void languageField(Rect, bool sideB = false);
  bool choiceKey(State&, const string& key, bool ctrl) const;
  std::vector<Scroll> scrolls;
  string report() const;
  string conditions;
  double elapsed = 0;
  void box(Rect r, unsigned color = panel, int radius = 0, bool gradient = false)
  {
    plates.push_back({r, color, radius, gradient});
  }
  LabelSpec& text(Rect r, const string& value, int size = body, unsigned color = fg, bool emphasis = false,
                  bool center = false);
  void hit(Rect r, Action action, string tip = {});
  void btn(Rect r, const string& value, Action action, bool active = false, string tip = {});
  void toggle(Rect r, const string& title, const string& key);
  void field(Rect r, const string& key, const string& hint, bool multi = false);
  void tabs(Rect r, const std::vector<string>& titles);
  int scroll(Rect r, const string& key, int total, int visible);
  Grid grid(Rect r, const string& key, int items, int minWidth, int height);
  void row(Rect r, int pos, const string& title, const string& value, int titleWidth, bool expand = true);
  void rows(Rect r, const string& key, const Rows&, int titleWidth = 115);
  void inspect(Rect r, const string& title, const string& value);
  void image(Rect r, std::shared_ptr<const Image> img)
  {
    if (img->status != RasterStatus::Ready)
      text({r.x + 2, r.y, r.w - 4, 20}, img->issue(), 12, warning, true);
    images.emplace_back(r, std::move(img));
  }
  void image(Rect r, Image img) { image(r, std::make_shared<const Image>(std::move(img))); }
  void preview(Rect r, const string& family, int weight, int width, int slant, const Paint& paint);
  int size();
  Paint paint();
  Params params();
};
// A single worker-owned face at 32 px, default axes/palette and theme foreground.
// Switching face or catalog replaces the entire cache, including negative results.
struct EmojiThumbnails
{
  static constexpr size_t smallBudget = 2 * 1024 * 1024;
  static constexpr int width = 44, height = 36;
  int font = -1;
  std::unique_ptr<Face> face;
  bool missingSvgHooks = false;
  Tiles tiles{smallBudget};
  std::map<unsigned, RasterStatus> failures;
  static constexpr int unknown = -2, label = -1;
  std::vector<int> glyphs;
  std::shared_ptr<const Image> get(int index, const string& text, bool qualified = true);
  RasterStatus probe();

private:
  int shape(const string&) const;
  std::shared_ptr<const Image> tile(unsigned gid);
};

enum class SequenceStatus : uint8_t
{
  Single,
  Multiple,
  Missing,
  Indeterminate
};
SequenceStatus sequenceStatus(const Shape&, const string& text);
std::vector<string> emojiOptions(const string& key);
const char* statusName(SequenceStatus status);
Image sequenceTile(Face&, const Params&, const string&, unsigned color);
void emojiFilter(Frame&, Rect, const string& key, const string& label);
struct SequenceScan
{
  string key;
  std::vector<SequenceStatus> results;
  std::vector<unsigned> singleGids; // Fully-qualified entries, indexed by catalog position.
  using Counts = std::array<int, 4>;
  std::map<string, Counts> versions;
  void analyze(Face& face, const Params& params);
  struct Preview
  {
    Shape shape;
    std::vector<GlyphRaster> raster;
    std::shared_ptr<const Image> image;
    string text, observation, evidence;
  };
  void preview(Preview&, Face&, const Params&, int w, int h, const std::vector<Point>* compare) const;
  std::vector<Preview> previews;
  unsigned foreground = 0;
};

struct Workspace
{
  Config system = configuration(), custom{nullptr, FcConfigDestroy};
  string customPath, configError;
  bool configWarning = false;
  Catalog catalog{system.get()};
  Typography type = theme::resolve(catalog);
  unsigned generation = 0, configurationVersion = 0;
  std::map<string, Font> extra;
  std::vector<int> families, counts, matchingFaces;
  void support(State&, const Font&);
  size_t matchCount = 0;
  string filterKey;
  Tiles gridTiles{4 * 1024 * 1024}, samples{1024 * 1024};
  std::weak_ptr<const Image> familyStrip;
  std::tuple<string, string, int, int> stripKey;
  // Reuse the current preview during family scrolling without keeping off-page textures alive.
  struct Preview
  {
    std::weak_ptr<const Image> image;
    std::tuple<int, int, int, unsigned, unsigned, bool, bool> key;
    string text, language;
    size_t glyphs = 0;
    int missing = 0;
    bool clipped = false;
  } preview;
  struct Shaped
  {
    string key, text, sequence;
    Shape result;
    std::vector<unsigned> boundaries;
    std::weak_ptr<const Image> preview;
    std::tuple<unsigned, unsigned, bool, bool> paint;
  } shaped;
  void refresh(State& s);
  void clearFace();
  std::unique_ptr<Face> active;
  std::vector<Cell> cells;
  Rows info;
  string faceKey, searchKey;
  std::vector<Cell> filtered;
  // One immutable strike and its outline, shared across grid scrolls on the active face.
  std::tuple<int, int, int, unsigned, unsigned, bool, bool> inspectionKey;
  std::shared_ptr<const Image> inspection;
  int selectedGid = -1;
  Rows glyphInfo;
  int mappedPoint = -1;
  icu::UnicodeSet unicodeResults;
  string unicodeKey;
  SequenceScan scan;
  string emojiKey;
  bool probed = false;
  std::vector<int> emojiHits;
  EmojiThumbnails thumbnails;
  struct Probe
  {
    size_t font;
    string key;
    RasterStatus status;
  };
  std::vector<Probe> emojiProbes;
  void prepareEmojiFace();
  // A row references only pixels still owned by a visible frame. The tile LRU
  // remains independent of the current viewport.
  struct EmojiRow
  {
    int first = -1, width = 0;
    std::weak_ptr<const Image> pixels;
    std::vector<RasterStatus> rendering; // Visible raw tiles only.
  };
  std::vector<EmojiRow> emojiRows;
  void filterEmoji(State&, bool raw);
  void emojiGrid(Frame&, Rect, const Params* raw = nullptr);
  void sequences(Frame&, Rect, const Font&, Face&);
  Analysis analysis;
  string analyzedText;
  string matchKey;
  Match matched;
  // Candidate details are valid only for the current match and visible preview.
  struct Candidate
  {
    int rank = -1, pixels = 0;
    string file, text;
    Rows rows;
    std::weak_ptr<const Image> preview;
  } candidate;
  struct Comparison
  {
    Match match;
    string text;
    Shape shape;
    std::vector<unsigned> boundaries;
    std::shared_ptr<const Image> preview;
    size_t bytes = 0;
    string error;
  };
  std::map<string, std::shared_ptr<Comparison>> comparisons;
  size_t comparisonBytes = 0;
  std::map<string, std::vector<string>> files;
  void compare(Frame&, Rect, Request, bool configs);
  std::shared_ptr<Comparison> evaluate(const Request&, const string& path, int previewWidth);
  void analysisReport(Frame&);
  Font selectedFont(const State& s);
  Face& face(const Font& font, int size, const string& axes);
  Frame build(State state, int width, int height);
  void fonts(Frame&, Rect, const Font&);
  void glyphs(Frame&, Rect, const Font&, Face&);
  void fallback(Frame&, Rect);
  void unicode(Frame&, Rect);
  void shaping(Frame&, Rect, const Font&);
  void config(Frame&, Rect);
  void choices(Frame&, Rect);
  FcConfig* current(const State& s);
};
string fileIdentity(const Font& font);
int integer(const string& text, int lo, int hi, const string& label);
string flatten(const Rows&);
} // namespace explorer
