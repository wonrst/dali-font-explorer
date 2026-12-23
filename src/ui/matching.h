// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "workspace.h"

namespace explorer
{
// Pair each occurrence with its 1-based rank in the opposite list. Zero
// means an insertion or removal. Repeated names keep their original order.
struct Ranks
{
  std::vector<int> previous, next;
  int added = 0, removed = 0;
  bool reordered = false;
};
template <typename T, typename Key>
Ranks compareRanks(const std::vector<T>& from, const std::vector<T>& to, Key key)
{
  std::map<string, std::vector<int>> positions;
  for (int i = int(from.size()); i > 0; --i)
    positions[key(from[i - 1])].push_back(i);
  Ranks result{std::vector<int>(to.size()), std::vector<int>(from.size())};
  result.removed = int(from.size());
  int last = 0;
  for (int i = 0; i < int(to.size()); ++i)
  {
    auto item = positions.find(key(to[i]));
    if (item == positions.end() || item->second.empty())
    {
      ++result.added;
      continue;
    }
    auto& ranks = item->second;
    --result.removed;
    result.reordered |= ranks.back() < last;
    last = ranks.back();
    result.previous[i] = last;
    result.next[last - 1] = i + 1;
    ranks.pop_back();
  }
  return result;
}
string identity(const Font&);
Request matchRequest(Frame&);
string matchKeyFor(const string& path, const Request&);
string patternReport(const Match&);
string valueInfo(const PatternValue&);
string propertyChange(const PatternValues&, const PatternValues&);
void languageChoices(Frame&, Rect);
void pipeline(Frame&, Rect, const Match&);
void reportButton(Frame&, Rect);
} // namespace explorer
