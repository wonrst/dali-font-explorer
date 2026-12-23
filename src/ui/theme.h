// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <cstdint>
#include <string>

namespace explorer
{
struct Catalog;
namespace theme
{
constexpr uint32_t base = 0xf7f9fd, nav = 0xf0f3fa, panel = 0xffffff, line = 0xe1e6f0, button = 0xe9eef7,
                   fg = 0x242f46, dim = 0x53617a, faint = 0x64728b, accent = 0x385ccc, selected = 0xe2eaff,
                   blue = 0x654bc0, warning = 0xa44e17, changed = 0xfff2df, stroke = 0xcdd6e6, thumb = 0x98a8c4,
                   start = 0x4069dc, end = 0x7953d6, hover = 0x5078d9, focus = 0x5275de, selection = 0xbfd3ff;
constexpr unsigned runs[] = {accent, blue, 0x965414, 0x863d98, 0xa0365c, 0x167651, 0x0d698c};
constexpr int space = 4, gutter = space * 2, inset = space * 3, section = space * 4, radius = 6, border = 1,
              icon = 22, control = 34, body = 14, small = 12, heading = 17, title = 30, familyTitle = 26,
              hoverDelay = 500;
constexpr int light = 50, regular = 80, medium = 100; // Fontconfig weights
struct Typography
{
  std::string family;
  int display = regular, emphasis = regular;
};
Typography resolve(const Catalog&);
} // namespace theme
using namespace theme;
} // namespace explorer
