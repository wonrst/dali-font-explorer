// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <string>
#include <vector>

namespace explorer
{
// Non-owning view into the same immutable UTS #51 data for both browsers.
struct Emoji
{
  const char *text, *name, *group, *subgroup, *version, *type, *form;
  bool variation, variationBase, skinTone;
  bool qualified() const;
  std::string summary() const;
  std::string description() const;
};

const char* emojiRelease();
int emojiCount();
Emoji emojiAt(int index);
std::vector<std::string> emojiGroups();
std::vector<std::string> emojiVersions();
std::vector<int> searchEmoji(const std::string& query, const std::string& group = {},
                             const std::string& version = {}, const std::string& form = {},
                             const std::string& type = {});
} // namespace explorer
