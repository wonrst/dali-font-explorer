// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <cstdint>
#include <string>
#include <unicode/uniset.h>
#include <utility>
#include <vector>
namespace explorer
{
using Rows = std::vector<std::pair<std::string, std::string>>;
std::string number(double value, int decimals = 2);
std::string hex(int cp, int width = 4);
std::string code(int cp);
std::string utf8(int cp);
std::string fold(const std::string& text);
std::string name(int cp);
std::string token(int cp);
std::string block(int cp);
std::string script(int cp);
int parseCode(const std::string& input);
struct Point
{
  int cp, byte, unit;
};
void validateUtf8(const std::string& text);
std::vector<Point> decode(const std::string& text);
std::vector<std::string> split(const std::string& value, char sep);

struct Analysis
{
  std::vector<Point> points;
  int units = 0;
  std::vector<std::string> clusters;
  Rows scripts, bidi;
  std::string visible, sequence;
};
std::string category(int cp);
std::string bidi(int cp);
std::string unicodeVersion();
std::string sequence(const std::string& text);
Analysis analyze(const std::string& text, bool runs = true);
Rows properties(int cp);
Rows normalization(const std::string& text);
Rows encodings(const std::string& text);
icu::UnicodeSet characters(const std::string& query, const std::string& block, const std::string& script,
                           const std::string& category, bool emoji, bool all = false);
bool matchesName(int cp, const std::string& folded);
std::string fromCodes(const std::string&);
std::string changePoint(const std::string&, int index, int delta);
} // namespace explorer
