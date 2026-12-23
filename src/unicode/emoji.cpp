// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "emoji.h"
#include "profile.h"
#include "unicode.h"
#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace explorer
{
namespace
{
struct Entry
{
  uint32_t text, name, subgroup, type, form;
  uint8_t group, version;
  bool variation, variationBase, skinTone;
};
#include "emoji-data.inc"
} // namespace

const char* emojiRelease()
{
  return release;
}
int emojiCount()
{
  return std::size(entries);
}
Emoji emojiAt(int index)
{
  auto& e = entries[index];
  return {pool + e.text, pool + e.name, groups[e.group], pool + e.subgroup, versions[e.version],
          pool + e.type, pool + e.form, e.variation,     e.variationBase,   e.skinTone};
}
std::vector<std::string> emojiGroups()
{
  return {std::begin(groups), std::end(groups)};
}
std::vector<std::string> emojiVersions()
{
  return {std::begin(versions), std::end(versions) - 1};
}

bool Emoji::qualified() const
{
  return std::string_view(form) == "fully-qualified";
}
std::string Emoji::summary() const
{
  return (*version ? std::string("E") + version + "   ·   " : "") + type + "   ·   " + form;
}
std::string Emoji::description() const
{
  return summary() + "\n" + group + "   /   " + subgroup;
}

std::vector<int> searchEmoji(const std::string& query, const std::string& group, const std::string& version,
                             const std::string& form, const std::string& type)
{
  profile::Scope timer(profile::stats.emojiSearch);
  auto q = fold(query);
  std::string codes;
  if (!q.empty() && (q.size() >= 4 || q.find('+') != std::string::npos))
    try
    {
      codes = fromCodes(q);
    }
    catch (const std::invalid_argument&)
    {
      // Ordinary name or literal emoji.
    }

  std::vector<int> result;
  result.reserve(emojiCount());
  for (int i = 0; i < emojiCount(); ++i)
  {
    if (!(i % 128))
      profile::checkpoint();
    auto e = emojiAt(i);
    if ((!version.empty() && version != e.version) || (!group.empty() && group != e.group))
      continue;
    if (form == "VS15 / VS16")
    {
      if (!e.variation)
        continue;
    }
    else if (form.empty() ? !e.qualified() : form != "All forms" && form != e.form)
      continue;
    std::string_view text(e.text);
    if (type == "Skin tones")
    {
      if (!e.skinTone)
        continue;
    }
    else if (!type.empty() && type != e.type)
      continue;
    if (q.empty() || text.find(query) != text.npos || (!codes.empty() && text.find(codes) != text.npos) ||
        fold(e.name).find(q) != q.npos || fold(e.subgroup).find(q) != q.npos ||
        fold(sequence(e.text)).find(q) != q.npos || matchesName(decode(e.text).front().cp, q))
      result.push_back(i);
  }
  return result;
}
} // namespace explorer
