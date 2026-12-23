// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>

namespace explorer::profile
{
using Clock = std::chrono::steady_clock;
inline const bool enabled = std::getenv("EXPLORER_TRACE") != nullptr;
inline double ms(Clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
struct Stats
{
  double queue = 0, catalog = 0, search = 0, unicode = 0, matching = 0, fallback = 0, face = 0, mapping = 0,
         shaping = 0, raster = 0, bitmap = 0, hbFont = 0, hbBuffer = 0;
  double compose = 0, emojiSearch = 0, tileLookup = 0;
  size_t hbCalls = 0, loads = 0, scales = 0, rowReuse = 0, fallbackLabels = 0, colorTiles = 0;
  size_t entries = 0, bytes = 0, hits = 0, misses = 0, evictions = 0, matchHits = 0;
};
inline thread_local Stats stats;
struct Scope
{
  double& counter;
  Clock::time_point begin;
  explicit Scope(double& counter) : counter(counter)
  {
    if (enabled)
      begin = Clock::now();
  }
  ~Scope()
  {
    if (enabled)
      counter += ms(begin);
  }
};

// Installed only on the analysis thread. A superseded job must never publish a partial cache.
struct Cancelled
{
};
inline thread_local const std::atomic<unsigned>* latest = nullptr;
inline thread_local unsigned version = 0;
inline void checkpoint()
{
  if (latest && version != latest->load(std::memory_order_relaxed))
    throw Cancelled{};
}
} // namespace explorer::profile
