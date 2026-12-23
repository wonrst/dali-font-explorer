// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#ifdef EXPLORER_SCALE_TEST
#include "scale.h"
#endif
#include "ui/canvas.h"
#include "ui/workspace.h"
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <dali-ui-foundation/dali-ui-foundation.h>
#include <dali-ui-foundation/public-api/gradient/gradient-stop-node.h>
#include <dali-ui-foundation/public-api/gradient/linear-gradient.h>
#include <dali-ui-foundation/public-api/layouts/absolute-layout-params.h>
#include <dali/devel-api/adaptor-framework/application.h>
#include <dali/public-api/adaptor-framework/clipboard.h>
#include <dali/public-api/adaptor-framework/timer.h>
#include <dali/public-api/adaptor-framework/ui-context.h>
#include <dali/public-api/adaptor-framework/window-data.h>
#include <iostream>
#include <limits>
#include <mutex>
#include <thread>

namespace explorer
{
using namespace Dali;
using namespace Dali::Ui;
using Window = Dali::Window;
using Clock = std::chrono::steady_clock;
const auto appStart = Clock::now();

// Only the worker touches the font catalog, FT faces, shaping buffers and analysis caches.
class Worker
{
  struct Job
  {
    State state;
    int w, h;
    unsigned version;
    Clock::time_point queued;
  };
  std::mutex mutex;
  std::condition_variable ready;
  std::optional<Job> job;
  std::optional<Frame> result;
  std::atomic<unsigned> revision{0};
  unsigned posted = 0, merged = 0, dropped = 0, done = 0;
  bool stop = false;
  std::thread thread;
  void run()
  {
    std::unique_ptr<Workspace> workspace;
    std::unique_lock lock(mutex);
    while (true)
    {
      ready.wait(lock, [&] { return stop || job; });
      if (stop)
        return;
      auto task = std::move(*job);
      job.reset();
      lock.unlock();
      profile::stats = {};
      profile::latest = &revision;
      profile::version = task.version;
      if (profile::enabled)
        profile::stats.queue = profile::ms(task.queued);
      Frame out{};
      try
      {
        if (!workspace)
        {
          workspace = std::make_unique<Workspace>();
#ifdef EXPLORER_SCALE_TEST
          auto dataset = std::getenv("EXPLORER_DATASET"), count = std::getenv("EXPLORER_ITEMS");
          if (dataset && count)
            test::seed(*workspace, task.state, dataset, std::stoi(count));
#endif
        }
        out = workspace->build(std::move(task.state), task.w, task.h);
      }
      catch (const profile::Cancelled&)
      {
      }
      catch (const std::exception& e)
      {
        out.text({20, 10, task.w - 40, 50}, e.what(), 16, warning);
      }
      lock.lock();
      if (task.version == revision)
      {
        result = std::move(out);
        ++done;
      }
      else
        ++dropped;
    }
  }

public:
  Worker() : thread([this] { run(); }) {}
  void cancel()
  {
    std::lock_guard lock(mutex);
    ++revision;
    job.reset();
    result.reset();
  }
  ~Worker()
  {
    {
      std::lock_guard lock(mutex);
      stop = true;
      ++revision;
      job.reset();
    }
    ready.notify_one();
    thread.join();
    if (profile::enabled)
      std::cerr << "jobs submitted=" << posted << " merged=" << merged << " dropped=" << dropped
                << " completed=" << done << " pending=" << int(bool(job)) << "\n";
  }
  void request(const State& s, int w, int h)
  {
    std::lock_guard lock(mutex);
    result.reset();
    ++posted;
    merged += job.has_value();
    job = Job{s, w, h, ++revision, profile::enabled ? Clock::now() : Clock::time_point{}};
    ready.notify_one();
  }
  std::optional<Frame> take()
  {
    std::lock_guard lock(mutex);
    return std::exchange(result, std::nullopt);
  }
};
class App : public ConnectionTracker
{
  Application app;
  Window win;
  AbsoluteLayout root, back, pictures, overlay, labels, inputs;
  std::vector<View> plates;
  std::vector<Label> texts;
  struct Picture
  {
    View view;
    Renderer renderer;
    Texture texture;
    VertexBuffer vertices;
    bool pixelated = false;
    int w = 0, h = 0;
    Rect bounds{};
  };
  std::vector<Picture> rasters;
  std::map<string, View> editors;
  Shader shader;
  Sampler nearest;
  CanvasView rail, inspector;
  Label tip;
  View highlight;
  Ui::Gradient::Linear gradient{Vector2(-0.5f, 0), Vector2(0.5f, 0)};
  double uploadMs = 0, pixelMs = 0;
  size_t uploaded = 0, allocations = 0;
  int frameNumber = 0;
  Clock::time_point inputAt, submitted, lastScroll;
  bool moreScroll = false;
  struct Drag
  {
    Scroll scroll;
    int grab, lastY;
  };
  std::optional<Drag> drag;
  Timer timer;
  State state;
  Frame frame{};
  std::unique_ptr<Frame> underChooser;
  Worker worker;
  float scale = 1;
  int width = 0, height = 0, mx = 0, my = 0;
  bool resized = false, correctSize = false;
  bool painting = false, waiting = false;
  std::optional<Clock::time_point> submitAt;
  Clock::time_point hoverAt;
  string hover;
  void place(View v, Rect a)
  {
    v.SetLayoutParams(AbsoluteLayoutParams::New().SetBounds(LayoutRect(round(a.x * scale), round(a.y * scale),
                                                                       std::max(1.f, round(a.w * scale)),
                                                                       std::max(1.f, round(a.h * scale)))));
  }
  AbsoluteLayout layer()
  {
    auto v = AbsoluteLayout::New();
    v.SetRequestedWidth(MATCH_PARENT);
    v.SetRequestedHeight(MATCH_PARENT);
    root.Add(v);
    return v;
  }
  // One mesh per visible image. Additional strips share its texture and draw call.
  void mesh(Picture& p, const Image& img, Rect selection)
  {
    struct Vertex
    {
      Vector2 position, uv;
      Vector4 color;
    };
    std::vector<Vertex> vertices;
    vertices.reserve(6 * (2 + img.bands.size()));
    auto quad = [&](float l, float t, float r, float b, Vector4 color, bool localUv)
    {
      auto vertex = [&](float x, float y)
      {
        Vector2 uv = localUv ? Vector2((x - l) / (r - l), (y - t) / (b - t)) : Vector2(x, y);
        vertices.push_back({Vector2(x, y), uv, color});
      };
      // Clip strips to the viewport without changing the glyph texture coordinates.
      float x0 = std::max(0.f, l), y0 = std::max(0.f, t);
      float x1 = std::min(1.f, r), y1 = std::min(1.f, b);
      if (x1 <= x0 || y1 <= y0)
        return;
      vertex(x0, y0);
      vertex(x1, y0);
      vertex(x0, y1);
      vertex(x1, y0);
      vertex(x1, y1);
      vertex(x0, y1);
    };
    auto bg = UiColor(img.background).GetRgba();
    if (auto g = img.inspection)
    {
      auto fill = bg;
      fill.a = 0;
      quad(0, 0, 1, 1, fill, false);
      float x = (g->x + g->left * g->scale) / g->width;
      float y = (g->y - g->top * g->scale) / g->height;
      quad(x, y, x + img.w * g->scale / g->width, y + img.h * g->scale / g->height, bg, true);
    }
    else
      quad(0, 0, 1, 1, bg, false);
    // Reuse the same transparent row pixels when the selection changes.
    if (selection.w)
    {
      float left = float(selection.x) / p.bounds.w, right = float(selection.x + selection.w) / p.bounds.w;
      float bottom = float(selection.h) / p.bounds.h;
      quad(left, 0, right, bottom, UiColor(selected).GetRgba(), false);
      auto stripe = UiColor(accent).GetRgba();
      stripe.a = 0;
      quad(left, bottom - 2.f / p.bounds.h, right, bottom, stripe, false);
    }
    for (auto& line : img.bands)
    {
      auto color = UiColor(line.color).GetRgba();
      if (line.behind)
        color = color * .75f + bg * .25f;
      else
        color.a = 0;
      quad(line.x / img.w, line.y / img.h, (line.x + line.w) / img.w, (line.y + line.h) / img.h, color, false);
    }
    p.vertices.SetData(vertices.data(), vertices.size());
  }
  void picture(size_t i, Rect r, const Image& img, const Image* previous, bool selectionChanged)
  {
    if (!shader)
    {
      shader = Shader::New(R"(
//@version 100
INPUT highp vec2 aPosition;
INPUT highp vec2 aUv;
INPUT mediump vec4 aBackdrop;
OUTPUT highp vec2 vUv;
OUTPUT mediump vec4 vBackdrop;
UNIFORM_BLOCK Vertex
{
 UNIFORM highp mat4 uMvpMatrix;
 UNIFORM highp vec3 uSize;
};
void main(){
 vUv=aUv;
 vBackdrop=aBackdrop;
 gl_Position=uMvpMatrix*vec4((aPosition-0.5)*uSize.xy,0.,1.);
}
)",
                           R"(
//@version 100
INPUT highp vec2 vUv;
INPUT mediump vec4 vBackdrop;
UNIFORM sampler2D sTexture;
void main(){
 mediump vec4 ink=TEXTURE(sTexture,vUv)*vBackdrop.a;
 gl_FragColor=vec4(ink.rgb+vBackdrop.rgb*(1.-ink.a),1.);
}
)");
      nearest = Sampler::New();
      nearest.SetFilterMode(FilterMode::NEAREST, FilterMode::NEAREST);
    }
    if (i >= rasters.size())
    {
      Picture p;
      p.view = View::New();
      p.view.SetSensitive(false);
      pictures.Add(p.view);
      p.vertices = VertexBuffer::New(Property::Map()
                                         .Add("aPosition", Property::VECTOR2)
                                         .Add("aUv", Property::VECTOR2)
                                         .Add("aBackdrop", Property::VECTOR4));
      auto geometry = Geometry::New();
      geometry.AddVertexBuffer(p.vertices);
      geometry.SetType(Geometry::TRIANGLES);
      p.renderer = Renderer::New(geometry, shader);
      p.view.AddRenderer(p.renderer);
      rasters.push_back(p);
    }
    auto& p = rasters[i];
    if (!p.texture || !p.view.IsVisible() || resized || !(p.bounds == r))
      place(p.view, r);
    p.bounds = r;
    p.view.SetVisible(true);
    bool newSize = !p.texture || p.w != img.w || p.h != img.h;
    bool pixelated = img.inspection && img.inspection->scale >= 1;
    if (newSize || !previous || previous->background != img.background || previous->bands != img.bands ||
        img.inspection || previous->inspection || selectionChanged)
      mesh(p, img, int(i) == frame.selectedRow ? frame.selectedCell : Rect{});
    if (newSize)
    {
      ++allocations;
      p.w = img.w;
      p.h = img.h;
      p.texture = Texture::New(TextureType::TEXTURE_2D, Pixel::RGBA8888, img.w, img.h);
    }
    if (newSize || p.pixelated != pixelated)
    {
      p.pixelated = pixelated;
      auto textures = TextureSet::New();
      textures.SetTexture(0, p.texture);
      if (pixelated)
        textures.SetSampler(0, nearest);
      p.renderer.SetTextures(textures);
    }
    size_t bytes = img.data.size() * sizeof(Rgba);
    if (!newSize && previous &&
        (previous == &img || !std::memcmp(previous->data.data(), img.data.data(), bytes)))
      return;
    uploaded += bytes;
    auto then = Clock::now();
    // Upload is deferred. Keep the worker's pixels immutable for the next frame comparison.
    auto data = new uint8_t[bytes];
    std::memcpy(data, img.data.data(), bytes);
    auto pixels = PixelData::New(data, bytes, img.w, img.h, 0, Pixel::RGBA8888, PixelData::DELETE_ARRAY, true);
    pixelMs += profile::ms(then);
    then = Clock::now();
    p.texture.Upload(pixels);
    uploadMs += profile::ms(then);
  }
  template <typename T> void field(T v, const Field& a, bool created)
  {
    auto& value = state[a.key];
    if (created)
    {
      v.SetTextColor(UiColor(fg));
      v.SetPlaceholderColor(UiColor(faint));
      v.SetCursorColor(UiColor(accent));
      v.SetSelectionEnabled(true);
      // Native paste otherwise stops at the controller default of 50 characters.
      v.SetMaximumLength(std::numeric_limits<int>::max());
      v.SetFocusable(true);
      v.SetTextHandleEnabled(false);
      v.SetSelectionColor(UiColor(selection));
      v.SetBackgroundColor(UiColor(panel));
      v.SetBorderlineColor(UiColor(stroke));
      v.FocusChangedSignal().Connect(this, &App::focusChanged);
      v.SetVerticalTextAlignment(Text::Alignment::CENTER);
      v.TextChangedSignal().Connect(this, &App::changed);
      inputs.Add(v);
      editors[a.key] = v;
    }
    v.SetVisible(true);
    if (created || resized || v.GetFontFamily() != frame.type.family.c_str())
      v.SetFontFamily(frame.type.family.c_str());
    v.SetBorderlineWidth(border * scale);
    v.SetCornerRadius(radius * scale);
    v.SetPlaceholder(a.hint.c_str());
    v.SetPadding(10 * scale, 0);
    v.SetFontSize((a.multi ? 18 : 14) * scale);
    place(v, a.r);
    if (value.find('\0') != string::npos)
    {
      v.SetEditable(false);
      v.SetText("[Embedded NUL: edit code points in Unicode / Builder]");
    }
    else
    {
      v.SetEditable(true);
      if (value != v.GetText().CStr())
        v.SetText(value.c_str());
    }
  }
  void focusChanged(View v, bool focused)
  {
    v.SetBorderlineColor(UiColor(focused ? theme::focus : stroke));
    v.SetBorderlineWidth((focused ? 2 : border) * scale);
  }
  // Emoji labels are a sparse, sorted subsequence of the search results. Align
  // matching IDs and the fixed preview/footer even when the label count changes.
  void recycleEmoji(Frame& old)
  {
    const auto& before = old.emojiLabels;
    const auto& after = frame.emojiLabels;
    if (before == after)
      return;
    const size_t start = frame.window.slot;
    const size_t last = old.labels.size(), next = frame.labels.size();
    if (last < start + before.size() || next < start + after.size() ||
        last - before.size() != next - after.size())
      return;
    if (next > last)
    {
      // Empty handles/specs are initialized by the normal binding path.
      old.labels.resize(next);
      if (texts.size() < next)
        texts.resize(next);
    }
    auto exchange = [&](size_t a, size_t b)
    {
      std::swap(old.labels[a], old.labels[b]);
      std::swap(texts[a], texts[b]);
    };
    // Matches never cross. Move left-bound slots forwards, right-bound slots
    // backwards, so an exchange can only displace a slot that is free.
    std::vector<std::pair<size_t, size_t>> right;
    auto align = [&](size_t from, size_t to)
    {
      if (from > to)
        exchange(from, to);
      else if (from < to)
        right.emplace_back(from, to);
    };
    size_t i = 0;
    for (size_t j = 0; j < after.size(); ++j)
    {
      while (i < before.size() && before[i] < after[j])
        ++i;
      if (i < before.size() && before[i] == after[j])
        align(start + i, start + j);
    }
    for (size_t k = 0; k < last - start - before.size(); ++k)
      align(start + before.size() + k, start + after.size() + k);
    for (auto it = right.rbegin(); it != right.rend(); ++it)
      exchange(it->first, it->second);
  }

  // Keep overlap in the same DALi Label. Full value/style checks below still apply
  // when a search changes the rows, or when two pages happen to have the same geometry.
  void recycleLabels(Frame& old)
  {
    const auto& next = frame.window;
    const auto& last = old.window;
    if (resized || frame.s.page != old.s.page || frame.s.tab != old.s.tab || next.slot != last.slot)
      return;
    if (!old.emojiLabels.empty() || !frame.emojiLabels.empty())
      return recycleEmoji(old);
    int delta = next.first - last.first;
    if (next.count != last.count || !delta || abs(delta) >= next.count ||
        size_t(next.slot + next.count) > old.labels.size())
      return;
    if (delta < 0)
      delta += next.count;
    auto shift = [&](auto& slots)
    {
      auto start = slots.begin() + next.slot;
      std::rotate(start, start + delta, start + next.count);
    };
    shift(texts);
    shift(old.labels);
  }
  void draw(Frame& old)
  {
    auto then = Clock::now();
    uploaded = allocations = 0;
    pixelMs = uploadMs = 0;
    highlight.SetVisible(false);
    const bool unchangedSize = old.w == frame.w && old.h == frame.h && old.s.zoom == frame.s.zoom;
    resized = !unchangedSize;
    recycleLabels(old);
    const bool sameType = frame.type.family == old.type.family && frame.type.display == old.type.display &&
                          frame.type.emphasis == old.type.emphasis;
    painting = true;
    size_t i = 0;
    for (auto& p : frame.plates)
    {
      if (i == plates.size())
      {
        auto v = View::New();
        v.SetSensitive(false);
        back.Add(v);
        plates.push_back(v);
      }
      if (unchangedSize && i < old.plates.size() && old.plates[i].r == p.r && old.plates[i].color == p.color &&
          old.plates[i].radius == p.radius && old.plates[i].gradient == p.gradient)
      {
        ++i;
        continue;
      }
      auto v = plates[i++];
      v.SetVisible(true);
      if (resized || i > old.plates.size() || !(p.r == old.plates[i - 1].r))
        place(v, p.r);
      if (p.gradient)
        v.SetBackgroundGradient(gradient);
      else
        v.SetBackgroundColor(UiColor(p.color));
      v.SetCornerRadius(p.radius * scale);
    }
    while (i < old.plates.size())
      plates[i++].SetVisible(false);
    if (resized || old.s.page != frame.s.page)
    {
      place(rail, {25, 133, icon, 46 * 5 + icon});
      navigation(rail, frame.s.page);
    }
    bool inspecting = false;
    i = 0;
    for (auto& [r, image] : frame.images)
    {
      const Image* prev = i < old.images.size() ? old.images[i].second.get() : nullptr;
      bool selectionChanged =
          (int(i) == frame.selectedRow || int(i) == old.selectedRow) &&
          (frame.selectedRow != old.selectedRow || !(frame.selectedCell == old.selectedCell) || !prev ||
           old.images[i].first.w != r.w);
      bool changed = resized || prev != image.get() || !(old.images[i].first == r) || selectionChanged;
      if (changed)
        picture(i, r, *image, prev, selectionChanged);
      if (image->inspection)
      {
        inspecting = true;
        if (!inspector)
        {
          inspector = CanvasView::New(Vector2(image->inspection->width, image->inspection->height));
          inspector.SetSensitive(false);
          inspector.SetRasterizationRequestManually(true);
          // Present the guides in the same frame as the selected glyph bitmap.
          inspector.SetSynchronousLoading(true);
          overlay.Add(inspector);
        }
        if (changed)
        {
          place(inspector, r);
          guides(inspector, *image->inspection);
        }
      }
      ++i;
    }
    if (inspector && !inspecting)
    {
      overlay.Remove(inspector);
      inspector.Reset();
    }
    while (i < old.images.size())
    {
      auto& r = rasters[i++];
      r.view.SetVisible(false);
      auto empty = TextureSet::New();
      r.renderer.SetTextures(empty);
      r.texture.Reset();
    }
    i = 0;
    size_t textUpdates = 0;
    auto labelStart = Clock::now();
    for (auto& spec : frame.labels)
    {
      if (!spec.specimen)
      {
        spec.family = frame.type.family;
        spec.weight = spec.size >= familyTitle ? frame.type.display
                      : spec.emphasis          ? frame.type.emphasis
                                               : regular;
      }
      if (i == texts.size())
        texts.emplace_back();
      if (!texts[i])
      {
        auto l = Label::New("");
        l.SetSensitive(false);
        l.SetTextOverflowMode(Text::OverflowMode::ELLIPSIS);
        l.SetVerticalTextAlignment(Text::Alignment::CENTER);
        labels.Add(l);
        texts[i] = l;
      }
      if (unchangedSize && i < old.labels.size())
      {
        const auto& prev = old.labels[i];
        if (spec.specimen == prev.specimen && spec.value == prev.value && spec.size == prev.size &&
            spec.color == prev.color && spec.emphasis == prev.emphasis && spec.center == prev.center &&
            spec.family == prev.family && spec.language == prev.language && spec.axes == prev.axes &&
            spec.weight == prev.weight && spec.width == prev.width && spec.slant == prev.slant)
        {
          if (!(spec.r == prev.r))
            place(texts[i], spec.r);
          ++i;
          continue;
        }
      }
      auto l = texts[i];
      const LabelSpec* prev = i < old.labels.size() && old.labels[i].size ? &old.labels[i] : nullptr;
      ++i;
      if (!prev)
        l.SetVisible(true);
      if (resized || !prev || !(prev->r == spec.r))
        place(l, spec.r);
      if (!prev || resized || prev->family != spec.family || prev->size != spec.size ||
          prev->weight != spec.weight || prev->slant != spec.slant || prev->width != spec.width ||
          prev->language != spec.language || prev->axes != spec.axes)
      {

        if (l.GetFontFamily() != spec.family.c_str())
          l.SetFontFamily(spec.family.c_str());
        l.SetFontSize(spec.size * scale);
        using Weight = Text::FontWeight;
        int a = spec.weight;
        l.SetFontWeight(a >= 210   ? Weight::BLACK
                        : a >= 205 ? Weight::EXTRA_BOLD
                        : a >= 200 ? Weight::BOLD
                        : a >= 180 ? Weight::SEMI_BOLD
                        : a >= 100 ? Weight::MEDIUM
                        : a >= 80  ? Weight::NORMAL
                        : a >= 75  ? Weight::BOOK
                        : a >= 55  ? Weight::DEMI_LIGHT
                        : a >= 50  ? Weight::LIGHT
                        : a >= 40  ? Weight::EXTRA_LIGHT
                                   : Weight::THIN);
        l.SetFontSlant(spec.slant == 100 ? Text::FontSlant::ITALIC
                       : spec.slant      ? Text::FontSlant::OBLIQUE
                                         : Text::FontSlant::NORMAL);
        constexpr int widths[] = {50, 63, 75, 87, 100, 113, 125, 150, 200};
        l.SetFontWidth(static_cast<Text::FontWidth>(std::lower_bound(widths, widths + 8, spec.width) - widths));
        if (l.GetLanguage() != spec.language.c_str())
          l.SetLanguage(spec.language.c_str());
        if (spec.axes.empty())
        {
          if (!l.GetFontVariation().Empty())
            l.SetFontVariation(Text::FontVariation::None());
        }
        else
          l.SetFontVariation(spec.axes.c_str());
      }
      if (!prev || prev->center != spec.center)
        l.SetHorizontalTextAlignment(spec.center ? Text::Alignment::CENTER : Text::Alignment::START);
      if (!prev || prev->color != spec.color)
        l.SetTextColor(UiColor(spec.color));
      // Limit layout work on long license, charset and sequence rows. The full value remains copyable.
      auto view = spec.value;
      if (state.page == Configuration && state.tab[Configuration] == 1)
      {
        for (size_t pos = 0; (pos = view.find('\t', pos)) != string::npos; pos += 4)
          view.replace(pos, 1, "    ");
      }
      if (view.size() > 4096)
      {
        size_t end = 4096;
        while (end && (view[end] & 0xc0) == 0x80)
          --end;
        view.resize(end);
        view += "…";
      }
      // Hidden pool entries have no previous spec and may still be multiline.
      if (spec.specimen || !prev || prev->specimen)
      {
        bool multiple = spec.specimen && view.find_first_of("\r\n") != string::npos;
        if (l.IsMultiLine() != multiple)
          l.SetMultiLine(multiple);
      }
      if (view != l.GetText().CStr())
      {
        ++textUpdates;
        l.SetText(view.c_str());
      }
    }
    while (i < old.labels.size())
      texts[i++].SetVisible(false);
    double labelMs = profile::ms(labelStart);
    for (auto& [k, v] : editors)
      if (std::none_of(frame.fields.begin(), frame.fields.end(), [&](auto& a) { return a.key == k; }))
      {
        if (v.IsVisible())
        {
          auto fm = FocusManager::Get();
          if (fm.GetCurrentFocusView() == v)
            fm.ClearFocus(win);
          v.SetVisible(false);
        }
      }
    for (auto& a : frame.fields)
    {
      auto v = editors[a.key];
      if (unchangedSize && sameType && v && v.IsVisible() &&
          std::any_of(old.fields.begin(), old.fields.end(),
                      [&](auto& b)
                      {
                        return a.key == b.key && a.r == b.r && a.hint == b.hint && frame.s.input.count(a.key) &&
                               old.s.input.count(b.key) && frame.s.input.at(a.key) == old.s.input.at(b.key);
                      }))
        continue;
      if (a.multi)
        field(v ? InputEditor::DownCast(v) : InputEditor::New(), a, !v);
      else
        field(v ? InputField::DownCast(v) : InputField::New(), a, !v);
    }
    painting = false;
    if (profile::enabled)
    {
      auto& m = frame.stats;
      auto applied = Clock::now();
      size_t textureBytes = 0;
      for (auto& q : frame.images)
        textureBytes += q.second->data.size() * sizeof(Rgba);
      std::cerr << "frame page=" << state.page << " tab=" << state.tab[state.page] << " id=" << ++frameNumber
                << " queue=" << m.queue << " analysis=" << frame.elapsed
                << " since-start=" << profile::ms(appStart)
                << " debounce=" << std::chrono::duration<double, std::milli>(submitted - inputAt).count()
                << " applied="
                << std::chrono::duration_cast<std::chrono::microseconds>(applied.time_since_epoch()).count()
                << " ui=" << profile::ms(then) << " catalog=" << m.catalog << " search=" << m.search
                << " unicode=" << m.unicode << " match=" << m.matching << " fallback=" << m.fallback
                << " face=" << m.face << " cmap=" << m.mapping << " shape=" << m.shaping
                << " hbFont=" << m.hbFont << " hbBuffer=" << m.hbBuffer << " raster=" << m.raster
                << " bitmap=" << m.bitmap << " pixels=" << pixelMs << " upload=" << uploadMs
                << " uploadBytes=" << uploaded << " newTextures=" << allocations
                << " textureBytes=" << textureBytes << " tiles=" << m.entries << " tileBytes=" << m.bytes
                << " hits=" << m.hits << " misses=" << m.misses << " evictions=" << m.evictions
                << " labels=" << labelMs << " setText=" << textUpdates << " tileLookup=" << m.tileLookup
                << " compose=" << m.compose << " emojiSearch=" << m.emojiSearch << " hbCalls=" << m.hbCalls
                << " loads=" << m.loads << " scales=" << m.scales << " rowReuse=" << m.rowReuse
                << " fallbackLabels=" << m.fallbackLabels << " colorTiles=" << m.colorTiles
                << " emojiTop=" << (frame.s.first.count("emojiGrid") ? frame.s.first.at("emojiGrid") : 0)
                << " matchHits=" << m.matchHits << " pending=" << int(moreScroll) << "\n";
      pendingCounts = true;
      if (std::getenv("EXPLORER_RENDER_CALLBACK"))
        win.AddFrameRenderedCallback(Callback<void(int32_t)>::New(
                                         [applied, input = inputAt](int32_t id)
                                         {
                                           std::cerr << "rendered id=" << id
                                                     << " after-ui=" << profile::ms(applied)
                                                     << " from-input=" << profile::ms(input)
                                                     << " since-start=" << profile::ms(appStart) << "\n";
                                         }),
                                     frameNumber);
    }
  }
  // Only the event thread touches DALi. Poll the result slot while a job is
  // outstanding, otherwise sleep until the next debounce or tooltip deadline.
  static constexpr unsigned pollInterval = 2;
  bool updateTimer()
  {
    unsigned delay = pollInterval;
    if (!waiting && !correctSize && !pendingCounts)
    {
      if (!submitAt && hover.empty())
        return false;
      auto next = submitAt.value_or(hoverAt);
      if (!hover.empty())
        next = std::min(next, hoverAt);
      using namespace std::chrono;
      delay = std::max(milliseconds(1), ceil<milliseconds>(next - Clock::now())).count();
    }
    if (timer.GetInterval() != delay)
      timer.SetInterval(delay);
    else if (!timer.IsRunning())
      timer.Start();
    return true;
  }
  // A dismissed chooser can reveal the original Shaping view without
  // rebuilding the uncached B side. Discard it on any change to the request.
  bool resumeShaping()
  {
    auto previous = std::move(underChooser);
    auto& s = previous->s;
    s["choice"] = state["choice"];
    if (state.page != Shaping || state.tab != s.tab || state.input != s.input || state.toggles != s.toggles ||
        state.fontId != s.fontId || state.refresh != s.refresh || state.zoom != s.zoom ||
        previous->w != round(width / scale) || previous->h != round(height / scale) ||
        state.first["diff"] != s.first["diff"] || state.first["output"] != s.first["output"])
      return false;
    if (waiting)
      worker.cancel();
    waiting = false;
    auto old = std::move(frame);
    frame = std::move(*previous);
    frame.s = state;
    frame.stats = {};
    frame.elapsed = 0;
    draw(old);
    return true;
  }
  void submit()
  {
    state.zoom = std::min({state.zoom, std::max(80, width * 100 / 1100), std::max(80, height * 100 / 740)});
    scale = std::min({state.zoom / 100.f, width / 1100.f, height / 740.f});
    submitted = Clock::now();
    submitAt.reset();
    if (underChooser && state.choice.empty() && resumeShaping())
      return;
    worker.request(state, round(width / scale), round(height / scale));
    waiting = true;
  }
  void receive()
  {
    if (auto f = worker.take())
    {
      auto old = std::move(frame);
      frame = std::move(*f);
      waiting = false;
      if (moreScroll)
      {
        auto offsets = std::move(state.first);
        state = frame.s;
        state.first = std::move(offsets);
        moreScroll = state.first != frame.s.first;
      }
      else
        state = frame.s;
      draw(old);
      if (state.page == Shaping && !state.choice.empty() && old.s.page == Shaping && old.s.choice.empty() &&
          old.s.details.empty() && old.s.notice.empty())
        underChooser = std::make_unique<Frame>(std::move(old));
      if (moreScroll)
      {
        moreScroll = false;
        inputAt = lastScroll;
        submit();
      }
    }
  }
  void schedule(int ms = 0)
  {
    drag.reset();
    inputAt = Clock::now();
    moreScroll = false;
    hover.clear();
    if (tip)
    {
      tip.SetVisible(false);
      highlight.SetVisible(false);
    }
    if (!ms)
      submit();
    else
    {
      if (waiting)
      {
        worker.cancel();
        waiting = false;
      }
      submitAt = inputAt + std::chrono::milliseconds(ms);
    }
    updateTimer();
  }
  void scrolled()
  {
    hover.clear();
    tip.SetVisible(false);
    highlight.SetVisible(false);
    if (waiting)
    {
      lastScroll = Clock::now();
      moreScroll = true;
      return;
    }
    inputAt = Clock::now();
    submit();
    updateTimer();
  }
  void scrollTo(const Scroll& sc, int next)
  {
    // Ignore offsets from a previous page while its replacement is being prepared.
    if (state.page != frame.s.page || state.tab != frame.s.tab || state.choice != frame.s.choice ||
        state.details != frame.s.details || state.zoom != frame.s.zoom)
      return;
    auto& pos = state.first[sc.key];
    next = std::clamp(next, 0, sc.maximum);
    if (next == pos)
      return;
    pos = next;
    scrolled();
  }
  bool dragScroll(Actor, TouchEvent e)
  {
    if (!drag || !e.GetPointCount() || e.GetState(0) != PointState::MOTION)
      return false;
    moveThumb(int(e.GetScreenPosition(0).y / scale));
    return true;
  }
  void moveThumb(int y)
  {
    if (y == drag->lastY)
      return;
    drag->lastY = y;
    const auto& sc = drag->scroll;
    scrollTo(sc, sc.offsetAt(y - drag->grab));
  }
  void changed(View v)
  {
    if (painting)
      return;
    for (auto& [key, editor] : editors)
      if (v == editor)
      {
        auto a = InputEditor::DownCast(v);
        auto value = a ? a.GetText() : InputField::DownCast(v).GetText();
        if (state[key].find('\0') != string::npos || state[key] == value.CStr())
          return;
        if (key == "compare")
          state.setLanguages(value.CStr());
        else
        {
          state[key] = value.CStr();
          state.reset(key);
        }
        state.notice.clear();
        schedule(state.inputDelay(key));
        return;
      }
  }
  bool pendingCounts = false;
  void counts()
  {
    int total = 0, visible = 0, renderers = 0;
    auto visit = [&](auto&& self, Actor a, bool shown) -> void
    {
      total++;
      shown = shown && a.IsVisible();
      if (shown)
      {
        visible++;
        renderers += a.GetRendererCount();
      }
      for (uint32_t j = 0; j < a.GetChildCount(); ++j)
        self(self, a.GetChildAt(j), shown);
    };
    visit(visit, root, true);
    std::cerr << "scene page=" << state.page << " tab=" << state.tab[state.page] << " actors=" << total
              << " visible=" << visible << " renderers=" << renderers << " raster=" << frame.images.size()
              << " textures=" << frame.images.size() + 1 + int(bool(inspector)) << "\n";
  }
  bool tick()
  {
    // SetPositionSize can synchronously emit ResizedSignal. Let its handler return first.
    if (std::exchange(correctSize, false))
    {
      auto rect = win.GetPositionSize();
      rect.width = std::max(1100, width);
      rect.height = std::max(740, height);
      win.SetPositionSize(rect);
    }
    if (pendingCounts)
    {
      counts();
      pendingCounts = false;
    }
    if (submitAt && Clock::now() >= *submitAt)
      submit();
    else if (waiting)
      receive();
    if (!hover.empty() && Clock::now() >= hoverAt)
    {
      int w = std::min({int(hover.size() * 8 + 24), 650, frame.w - 20});
      place(tip, {std::clamp(mx, 5, frame.w - w - 5), my + 45 > frame.h ? my - 38 : my + 18, w, 31});
      tip.SetFontSize(13 * scale);
      if (hover.size() > 1024)
      {
        size_t n = 1024;
        while (n && (hover[n] & 0xc0) == 0x80)
          --n;
        hover.resize(n);
        hover += "…";
      }
      tip.SetText(hover.c_str());
      tip.SetVisible(true);
      hover.clear();
    }
    return updateTimer();
  }
  string under(int x, int y)
  {
    for (auto i = frame.labels.rbegin(); i != frame.labels.rend(); ++i)
      if (i->r.contains(x, y))
        return i->value;
    return {};
  }
  bool moved(Actor, HoverEvent e)
  {
    if (!e.GetPointCount())
      return false;
    auto p = e.GetScreenPosition(0);
    mx = p.x / scale;
    my = p.y / scale;
    tip.SetVisible(false);
    hover.clear();
    highlight.SetVisible(false);
    for (auto it = frame.hits.rbegin(); it != frame.hits.rend(); ++it)
      if (it->r.contains(mx, my))
      {
        hover = it->tip;
        if (it->r.h < 90)
        {
          place(highlight, it->r);
          highlight.SetVisible(true);
        }
        break;
      }
    if (hover.empty())
      hover = under(mx, my);
    if (hover.size() < 16)
      hover.clear();
    hoverAt = Clock::now() + std::chrono::milliseconds(hoverDelay);
    if (!hover.empty())
      updateTimer();
    return false;
  }
  void copy(string t)
  {
    if (t == "@report")
      t = frame.report();
    auto clipboard = Clipboard::Get();
    if (t.find('\0') != string::npos)
      state.notice = "Text contains NUL. Copy an escaped format in Builder";
    else if (t.empty())
      state.notice = "No text to copy";
    else if (clipboard && clipboard.SetData(ClipboardData("text/plain;charset=utf-8", t.c_str())))
      state.notice = "Copied to clipboard";
    else
      state.notice = "Clipboard unavailable";
    schedule();
  }
  void touch(Window, TouchEvent e)
  {
    if (!e.GetPointCount())
      return;
    auto p = e.GetScreenPosition(0);
    int x = p.x / scale, y = p.y / scale;
    if (drag && e.GetState(0) == PointState::UP)
      moveThumb(y);
    drag.reset();
    if (e.GetState(0) != PointState::DOWN)
      return;
    if (x >= 166 && (state.page != frame.s.page || state.tab != frame.s.tab || state.choice != frame.s.choice ||
                     state.details != frame.s.details))
      return;
    for (auto& a : frame.fields)
      if (a.r.contains(x, y))
        return;
    FocusManager::Get().ClearFocus(win);
    state.notice.clear();
    if (e.GetMouseButton(0) == MouseButton::SECONDARY)
    {
      auto text = under(x, y);
      if (!text.empty())
        copy(text);
      return;
    }
    for (auto& sc : frame.scrolls)
      if (sc.maximum && sc.r.contains(x, y) && x >= sc.r.x + sc.r.w - 9)
      {
        int grab = y - sc.thumbY(frame.s.first.at(sc.key));
        bool onThumb = grab >= 0 && grab < sc.thumbHeight;
        drag = Drag{sc, onThumb ? grab : sc.thumbHeight / 2, y};
        if (!onThumb)
          scrollTo(sc, sc.offsetAt(y - drag->grab));
        return;
      }
    for (auto i = frame.hits.rbegin(); i != frame.hits.rend(); ++i)
      if (i->r.contains(x, y))
      {
        try
        {
          i->action(state);
        }
        catch (const std::exception& err)
        {
          state.notice = err.what();
        }
        if (!state.copy.empty())
          copy(std::exchange(state.copy, {}));
        schedule();
        return;
      }
  }
  bool wheel(Actor, WheelEvent e)
  {
    auto p = e.GetPoint();
    for (auto& sc : frame.scrolls)
      if (sc.r.contains(p.x / scale, p.y / scale))
      {
        scrollTo(sc, state.first[sc.key] + e.GetDelta() * std::min(3, sc.count));
        return true;
      }
    return false;
  }
  bool key(Window, KeyEvent e)
  {
    if (e.GetState() != KeyEvent::DOWN)
      return false;
    string k = e.GetKeyName().CStr();
    bool ctrl = e.IsCtrlModifier();
    auto fm = FocusManager::Get();
    auto current = fm.GetCurrentFocusView();
    if (k == "F5")
    {
      ++state.refresh;
      schedule();
      return true;
    }
    if (ctrl && k == "q")
    {
      app.Quit();
      return true;
    }
    if (k == "Escape")
    {
      fm.ClearFocus(win);
      state.choice.clear();
      state.details.clear();
      state.toggles.erase("enlarge");
      state.notice.clear();
      schedule();
      return true;
    }
    if (ctrl && k.size() == 1 && k[0] >= '1' && k[0] <= '6')
    {
      fm.ClearFocus(win);
      state.choice.clear();
      state.details.clear();
      state.notice.clear();
      state.page = Page(k[0] - '1');
      schedule();
      return true;
    }
    if ((ctrl && (k == "f" || k == "l")) || k == "Tab")
    {
      if (!frame.fields.empty())
      {
        size_t i = 0;
        if (k == "Tab")
        {
          for (auto& a : frame.fields)
          {
            ++i;
            if (editors[a.key] == current)
              break;
          }
          i %= frame.fields.size();
        }
        else
        {
          const auto matches = [&](const Field& field)
          {
            if (k == "l")
              return field.key == "text";
            return field.key != "text" && field.key != "size" && field.key != "lang";
          };
          auto it = std::find_if(frame.fields.begin(), frame.fields.end(), matches);
          if (it == frame.fields.end())
            return true;
          i = it - frame.fields.begin();
        }
        auto view = editors[frame.fields[i].key];
        fm.RequestFocus(view);
        if (ctrl)
        {
          if (auto a = InputEditor::DownCast(view))
            a.SelectWholeText();
          else
            InputField::DownCast(view).SelectWholeText();
        }
      }
      return true;
    }
    if (frame.choiceKey(state, k, ctrl))
    {
      if (state.choice.empty())
        fm.ClearFocus(win);
      schedule();
      return true;
    }
    // Let InputField and InputEditor own selection, cut and asynchronous paste.
    if (current)
      return false;
    if (ctrl && k == "c")
    {
      copy("@report");
      return true;
    }
    if (!frame.scrolls.empty())
    {
      auto it = std::find_if(frame.scrolls.begin(), frame.scrolls.end(),
                             [&](auto& sc) { return sc.r.contains(mx, my); });
      auto& sc = it == frame.scrolls.end() ? frame.scrolls.front() : *it;
      int offset = state.first[sc.key];
      if (k == "Prior" || k == "Page_Up")
        offset -= sc.count;
      else if (k == "Next" || k == "Page_Down")
        offset += sc.count;
      else if (k == "Home")
        offset = 0;
      else if (k == "End")
        offset = sc.maximum;
      else if (k == "Down")
        ++offset;
      else if (k == "Up")
        --offset;
      else
        return false;
      scrollTo(sc, offset);
      return true;
    }
    return false;
  }
  void resize(Window, Window::WindowSize size)
  {
    if (size.GetWidth() && size.GetHeight())
    {
      // Some window backends ignore the minimum-size hint.
      if (width != size.GetWidth() || height != size.GetHeight())
        correctSize = size.GetWidth() < 1100 || size.GetHeight() < 740;
      width = size.GetWidth();
      height = size.GetHeight();
      schedule(45);
    }
  }
  void init(Application)
  {
    gradient.SetStopNodes(
        {Ui::Gradient::StopNode(0, UiColor(theme::start)), Ui::Gradient::StopNode(1, UiColor(theme::end))});
    win = UiContext::Get().GetDefaultWindow();
    win.SetClass("DALi Font Explorer", "dali-font-explorer");
    win.SetMinimumSize(Window::WindowSize(1100, 740));
    win.SetBackgroundColor(UiColor(base).GetRgba());
    root = AbsoluteLayout::New();
    root.SetRequestedWidth(MATCH_PARENT);
    root.SetRequestedHeight(MATCH_PARENT);
    win.Add(root);
    back = layer();
    pictures = layer();
    rail = CanvasView::New(Vector2(icon, 46 * 5 + icon));
    rail.SetSensitive(false);
    rail.SetRasterizationRequestManually(true);
    pictures.Add(rail);
    overlay = layer();
    highlight = View::New();
    highlight.SetBackgroundColor(UiColor(theme::hover, 0.085f));
    highlight.SetSensitive(false);
    highlight.SetVisible(false);
    highlight.SetCornerRadius(radius);
    overlay.Add(highlight);
    labels = layer();
    inputs = layer();
    // Unconsumed cursor keys reach FocusManager at selection boundaries.
    // Tab is handled explicitly. Keep directional navigation in the editor.
    inputs.SetFocusNavigationCallback(FocusNavigationCallback::New(
        +[](View, FocusNavigationContext, FocusNavigationResult& result) { result.Stay(); }));
    // The window signal delivers press and release only. Motion comes from the root actor.
    root.TouchEventSignal().Connect(this, &App::dragScroll);
    root.HoverEventSignal().Connect(this, &App::moved);
    tip = Label::New("");
    tip.SetPadding(9, 0);
    tip.SetTextColor(UiColor(panel));
    tip.SetBackgroundColor(UiColor(fg));
    tip.SetCornerRadius(4);
    tip.SetSensitive(false);
    tip.SetVisible(false);
    tip.SetTextOverflowMode(Text::OverflowMode::ELLIPSIS);
    tip.SetVerticalTextAlignment(Text::Alignment::CENTER);
    root.Add(tip);
    timer = Timer::New(pollInterval);
    timer.TickSignal().Connect(this, &App::tick);
    win.ResizedSignal().Connect(this, &App::resize);
    win.TouchEventSignal().Connect(this, &App::touch);
    root.WheelEventSignal().Connect(this, &App::wheel);
    win.InterceptKeyEventSignal().Connect(this, &App::key);
    auto size = win.GetPositionSize();
    width = size.width;
    height = size.height;
    schedule();
  }

public:
  explicit App(Application a) : app(a) { app.InitSignal().Connect(this, &App::init); }
  // Scene teardown emits final hover events. Disconnect before frame data is destroyed.
  ~App() override { DisconnectAll(); }
};
} // namespace explorer
int main(int argc, char** argv)
{
  std::setlocale(LC_ALL, "");
  Dali::WindowData window;
  window.SetPositionSize(Dali::BoundsInteger(0, 0, 1380, 870));
  window.SetTransparency(false);
  window.SetMultiSampledAntiAliasingLevel(0);
  auto app = Dali::Application::New(&argc, &argv, "", false, window);
  auto config = Dali::Ui::UiConfig::New();
  config.Apply();
  explorer::App explorer(app);
  app.MainLoop();
}
