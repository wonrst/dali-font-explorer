// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "font/face.h"
#include "profile.h"
#include <list>

namespace explorer
{
// Worker-only. Each key describes the pixels of one sample or grid cell.
// Grid keys live within one active face, size and axes. Family samples use the catalog generation.
class Tiles
{
public:
  using Key = std::tuple<std::string, unsigned, int, int, unsigned>;
  explicit Tiles(size_t limit) : budget(limit) {}
  static size_t entryBytes(size_t pixels, const Key& key = {})
  {
    return sizeof(Image) + pixels * sizeof(Rgba) + std::get<0>(key).capacity() + sizeof(Entry) + sizeof(Key);
  }
  template <typename Raster> std::shared_ptr<const Image> get(Key key, Raster raster, bool cacheIssues = true)
  {
    auto start = profile::enabled ? profile::Clock::now() : profile::Clock::time_point{};
    auto it = entries.find(key);
    if (profile::enabled)
      profile::stats.tileLookup += profile::ms(start);
    if (it != entries.end())
    {
      order.splice(order.begin(), order, it->second.position);
      ++profile::stats.hits;
      return it->second.image;
    }
    ++profile::stats.misses;
    auto img = std::make_shared<const Image>(raster());
    auto size = entryBytes(img->data.capacity(), key);
    if (size > budget || img->status == RasterStatus::Failed ||
        (!cacheIssues && img->status != RasterStatus::Ready))
      return img;
    trim(budget - size);
    auto item = entries.emplace(std::move(key), Entry{std::move(img), size, {}}).first;
    try
    {
      order.push_front(item);
    }
    catch (...)
    {
      entries.erase(item);
      throw;
    }
    item->second.position = order.begin();
    bytes += size;
    return item->second.image;
  }
  void setBudget(size_t limit)
  {
    budget = limit;
    trim(limit);
  }
  void clear()
  {
    order.clear();
    entries.clear();

    bytes = 0;
  }
  size_t memory() const { return bytes; }
  size_t count() const { return entries.size(); }

private:
  void trim(size_t limit)
  {
    while (bytes > limit)
    {
      auto old = order.back();
      bytes -= old->second.bytes;
      order.pop_back();
      entries.erase(old);
      ++profile::stats.evictions;
    }
  }
  struct Entry;
  using Store = std::map<Key, Entry>;
  using Order = std::list<Store::iterator>;
  struct Entry
  {
    std::shared_ptr<const Image> image;
    size_t bytes;
    Order::iterator position;
  };
  size_t budget, bytes = 0;
  Store entries;
  Order order;
};
} // namespace explorer
