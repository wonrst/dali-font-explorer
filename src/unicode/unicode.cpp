// SPDX-FileCopyrightText: 2026 Bowon Ryu
// SPDX-License-Identifier: Apache-2.0

#include "unicode.h"
#include "profile.h"
#include <algorithm>
#include <charconv>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unicode/normalizer2.h>
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/uniset.h>
#include <unicode/unistr.h>
#include <unicode/uscript.h>
#include <unicode/utf8.h>

namespace explorer
{
std::string number(double v, int decimals)
{
  std::ostringstream s;
  s << std::fixed << std::setprecision(decimals) << v;
  auto out = s.str();
  if (decimals)
  {
    while (out.back() == '0')
      out.pop_back();
    if (out.back() == '.')
      out.pop_back();
  }
  return out;
}
std::string hex(int cp, int width)
{
  // Visible grid tooltips format thousands of scalar values per scroll.
  char digits[2 * sizeof(unsigned)];
  auto end = digits + sizeof(digits), p = end;
  unsigned value = cp;
  do
  {
    *--p = "0123456789ABCDEF"[value & 15];
    value >>= 4;
  } while (value);
  std::string out(std::max(0, width - int(end - p)), '0');
  out.append(p, end);
  return out;
}
std::string code(int cp)
{
  return "U+" + hex(cp);
}
std::string utf8(int cp)
{
  if (cp < 0 || cp > 0x10ffff || U_IS_SURROGATE(cp))
    throw std::invalid_argument("Not a Unicode scalar value");
  char buf[4];
  int n = 0;
  U8_APPEND_UNSAFE(buf, n, cp);
  return {buf, static_cast<size_t>(n)};
}
namespace
{
template <typename Visitor> void visitPoints(const std::string& t, Visitor visit)
{
  if (t.size() > INT32_MAX)
    throw std::length_error("Text too long for ICU");
  int32_t i = 0, units = 0, len = t.size();
  while (i < len)
  {
    int start = i;
    UChar32 cp;
    U8_NEXT(t.data(), i, len, cp);
    if (cp < 0)
      throw std::invalid_argument("Invalid UTF-8 at byte " + std::to_string(start));
    visit(Point{cp, start, units});
    units += U16_LENGTH(cp);
  }
}
} // namespace

void validateUtf8(const std::string& t)
{
  visitPoints(t, [](Point) {});
}
std::vector<Point> decode(const std::string& t)
{
  std::vector<Point> out;
  visitPoints(t, [&](Point p) { out.push_back(p); });
  return out;
}
int parseCode(const std::string& input)
{
  if (input.empty())
    return -1;
  auto points = decode(input);
  if (points.size() == 1)
    return points.front().cp;
  auto p = input.data(), end = p + input.size();
  if (input.rfind("U+", 0) == 0 || input.rfind("u+", 0) == 0 || input.rfind("0x", 0) == 0 ||
      input.rfind("0X", 0) == 0)
    p += 2;
  int value = 0;
  auto r = std::from_chars(p, end, value, 16);
  return r.ec == std::errc() && r.ptr == end && value >= 0 && value <= 0x10ffff ? value : -1;
}
std::string fold(const std::string& s)
{
  std::string out;
  icu::UnicodeString::fromUTF8(s).foldCase().toUTF8String(out);
  return out;
}
std::string name(int cp)
{
  char buf[256];
  UErrorCode e = U_ZERO_ERROR;
  u_charName(cp, U_EXTENDED_CHAR_NAME, buf, sizeof buf, &e);
  return U_SUCCESS(e) ? buf : "Unknown";
}
static std::string prop(int cp, UProperty p, UPropertyNameChoice choice = U_LONG_PROPERTY_NAME)
{
  auto s = u_getPropertyValueName(p, u_getIntPropertyValue(cp, p), choice);
  return s ? s : "Unknown";
}
std::string block(int cp)
{
  return prop(cp, UCHAR_BLOCK);
}
std::string script(int cp)
{
  return prop(cp, UCHAR_SCRIPT);
}
std::string token(int cp)
{
  if (U_IS_SURROGATE(cp) || !u_isdefined(cp) || u_iscntrl(cp) || u_isUWhiteSpace(cp) ||
      u_hasBinaryProperty(cp, UCHAR_DEFAULT_IGNORABLE_CODE_POINT))
    return "[" + name(cp) + "]";
  return utf8(cp);
}
std::vector<std::string> split(const std::string& value, char sep)
{
  std::vector<std::string> out;
  std::istringstream s(value);
  for (std::string v; std::getline(s, v, sep);)
    out.push_back(v);
  return out;
}

using std::string;
using std::to_string;
namespace
{
void checked(UErrorCode e)
{
  if (U_FAILURE(e))
    throw std::runtime_error(u_errorName(e));
}
string asUtf8(const icu::UnicodeString& t)
{
  string v;
  t.toUTF8String(v);
  return v;
}
string range(int start, int end)
{
  return "[" + to_string(start) + ", " + to_string(end) + ")";
}
string invisible(int c)
{
  static const std::map<int, string> tokens = {
      {0, "NUL"},      {9, "TAB"},      {10, "LF"},       {13, "CR"},       {32, "SPACE"},
      {160, "NBSP"},   {0xad, "SHY"},   {0x200b, "ZWSP"}, {0x200c, "ZWNJ"}, {0x200d, "ZWJ"},
      {0x200e, "LRM"}, {0x200f, "RLM"}, {0x202a, "LRE"},  {0x202b, "RLE"},  {0x202c, "PDF"},
      {0x202d, "LRO"}, {0x202e, "RLO"}, {0x2060, "WJ"},   {0x2066, "LRI"},  {0x2067, "RLI"},
      {0x2068, "FSI"}, {0x2069, "PDI"}, {0xfe0e, "VS15"}, {0xfe0f, "VS16"}, {0xfeff, "BOM"}};
  auto i = tokens.find(c);
  return i == tokens.end() ? token(c) : "[" + i->second + "]";
}
} // namespace
std::string unicodeVersion()
{
  UVersionInfo v;
  u_getUnicodeVersion(v);
  char buf[U_MAX_VERSION_STRING_LENGTH];
  u_versionToString(v, buf);
  return buf;
}
string category(int cp)
{
  return prop(cp, UCHAR_GENERAL_CATEGORY, U_SHORT_PROPERTY_NAME);
}
string bidi(int cp)
{
  return prop(cp, UCHAR_BIDI_CLASS, U_SHORT_PROPERTY_NAME);
}
string sequence(const string& text)
{
  string seq;
  visitPoints(text,
              [&](Point p)
              {
                if (!seq.empty())
                  seq += " ";
                seq += code(p.cp);
              });
  return seq;
}
Analysis analyze(const string& t, bool runs)
{
  Analysis out;
  out.points = decode(t);
  if (t.empty())
    return out;
  const auto u = icu::UnicodeString::fromUTF8(t);
  out.units = u.length();
  int start = 0;
  string last;
  for (int i = 0; i < int(out.points.size()); ++i)
  {
    auto c = out.points[i].cp;
    out.visible += invisible(c);
    if (i)
      out.sequence += " ";
    out.sequence += code(c);
    if (!runs)
      continue;
    auto current = script(c);
    if (last != current)
    {
      if (i)
        out.scripts.emplace_back(range(start, i), last);
      last = current;
      start = i;
    }
  }
  if (runs)
    out.scripts.emplace_back(range(start, out.points.size()), last);
  UErrorCode e = U_ZERO_ERROR;
  std::unique_ptr<UBreakIterator, decltype(&ubrk_close)> it(
      ubrk_open(UBRK_CHARACTER, "root", u.getBuffer(), u.length(), &e), ubrk_close);
  checked(e);
  int a = ubrk_first(it.get());
  for (int b = ubrk_next(it.get()); b != UBRK_DONE; a = b, b = ubrk_next(it.get()))
    out.clusters.push_back(asUtf8(u.tempSubStringBetween(a, b)));
  if (!runs)
    return out;
  std::unique_ptr<UBiDi, decltype(&ubidi_close)> bd(ubidi_open(), ubidi_close);
  if (!bd)
    throw std::bad_alloc();
  ubidi_setPara(bd.get(), u.getBuffer(), u.length(), UBIDI_DEFAULT_LTR, nullptr, &e);
  checked(e);
  for (int i = 0; i < u.length();)
  {
    int end;
    UBiDiLevel level;
    ubidi_getLogicalRun(bd.get(), i, &end, &level);
    out.bidi.emplace_back(range(i, end), string(level & 1 ? "RTL" : "LTR") + "   level " + to_string(level));
    i = end;
  }
  return out;
}
Rows normalization(const string& t)
{
  validateUtf8(t);
  auto u = icu::UnicodeString::fromUTF8(t);
  UErrorCode e = U_ZERO_ERROR;
  Rows out = {{"Original", t}};
  for (auto k : {"NFC", "NFD", "NFKC", "NFKD"})
  {
    auto instance = icu::Normalizer2::getInstance(
        nullptr, k[2] == 'K' ? "nfkc" : "nfc",
        k[std::char_traits<char>::length(k) - 1] == 'C' ? UNORM2_COMPOSE : UNORM2_DECOMPOSE, e);
    checked(e);
    auto v = instance->normalize(u, e);
    checked(e);
    out.emplace_back(k, asUtf8(v));
  }
  return out;
}
Rows encodings(const string& t)
{
  string bytes, units, words, cpp, raw, python, json, seq;
  auto join = [](string& v, const string& part)
  {
    if (!v.empty())
      v += ' ';
    v += part;
  };
  for (unsigned char ch : t)
  {
    auto v = hex(ch, 2);
    join(bytes, v);
    raw += "\\x" + v;
  }
  for (auto p : decode(t))
  {
    int c = p.cp;
    join(words, hex(c, 8));
    join(seq, code(c));
    auto add = [&](int v)
    {
      auto u = hex(v);
      join(units, u);
      json += "\\u" + u;
    };
    if (c <= 65535)
      add(c);
    else
    {
      add(U16_LEAD(c));
      add(U16_TRAIL(c));
    }
    string escape = c <= 65535 ? "\\u" + hex(c) : "\\U" + hex(c, 8);
    python += escape;
    // Basic source characters and controls are not all valid universal-character-names in C++17.
    if (c < 160)
      for (unsigned char ch : utf8(c))
        cpp += "\\x" + hex(ch, 2);
    else
      cpp += escape;
  }
  return {{"Plain text", t},
          {"U+ sequence", seq},
          {"UTF-8 hex", bytes},
          {"UTF-16 hex", units},
          {"UTF-32 hex", words},
          {"C++ Unicode", "u8\"" + cpp + "\""},
          {"C++ UTF-8", "u8\"" + raw + "\""},
          {"Python", "\"" + python + "\""},
          {"JSON", "\"" + json + "\""}};
}
Rows properties(int c)
{
  bool scalar = !U_IS_SURROGATE(c);
  Rows out = {{"Name", name(c)},
              {"Code point", code(c)},
              {"Decimal", to_string(c)},
              {"Status", !scalar                                                 ? "Surrogate • not scalar"
                         : u_hasBinaryProperty(c, UCHAR_NONCHARACTER_CODE_POINT) ? "Noncharacter scalar"
                         : u_isdefined(c)                                        ? "Assigned scalar"
                                                                                 : "Unassigned scalar"},
              {"Block", block(c)},
              {"Script", script(c)}};
  UScriptCode scripts[256];
  UErrorCode e = U_ZERO_ERROR;
  int n = uscript_getScriptExtensions(c, scripts, 256, &e);
  checked(e);
  string sc;
  for (int i = 0; i < n; ++i)
    sc += string(uscript_getName(scripts[i])) + " ";
  out.emplace_back("Extensions", sc);
  out.insert(out.end(), {{"Category", category(c) + "   " + prop(c, UCHAR_GENERAL_CATEGORY)},
                         {"Bidi", bidi(c) + "   " + prop(c, UCHAR_BIDI_CLASS)},
                         {"Combining", to_string(u_getCombiningClass(c))},
                         {"Line break", prop(c, UCHAR_LINE_BREAK)},
                         {"Grapheme break", prop(c, UCHAR_GRAPHEME_CLUSTER_BREAK)}});
  for (auto p : {UCHAR_EMOJI, UCHAR_EMOJI_PRESENTATION, UCHAR_EMOJI_MODIFIER, UCHAR_EMOJI_MODIFIER_BASE,
                 UCHAR_EMOJI_COMPONENT, UCHAR_EXTENDED_PICTOGRAPHIC})
    out.emplace_back(u_getPropertyName(p, U_LONG_PROPERTY_NAME), u_hasBinaryProperty(c, p) ? "Yes" : "No");
  if (scalar)
  {
    auto enc = encodings(utf8(c));
    out.insert(out.end(), enc.begin() + 2, enc.begin() + 5);
  }
  return out;
}

namespace
{
// ICU names, including algorithmic names and extended <...> labels, are ASCII.
bool containsName(int cp, UCharNameChoice kind, const string& folded)
{
  char buf[256];
  UErrorCode e = U_ZERO_ERROR;
  int n = u_charName(cp, kind, buf, sizeof buf, &e);
  if (U_FAILURE(e) || n < int(folded.size()))
    return false;
  for (int i = 0; i < n; ++i)
    if (buf[i] >= 'A' && buf[i] <= 'Z')
      buf[i] += 'a' - 'A';
  return std::string_view(buf, n).find(folded) != std::string_view::npos;
}
string normalized(string s)
{
  s = fold(s);
  for (auto& c : s)
    if (c == ' ' || c == '-')
      c = '_';
  return s;
}
void restrictProperty(icu::UnicodeSet& out, UProperty p, const string& text)
{
  if (text.empty())
    return;
  UErrorCode e = U_ZERO_ERROR;
  icu::UnicodeSet accepted, part;
  auto q = normalized(text);
  int exact = u_getPropertyValueEnum(p, text.c_str());
  for (int i = 0; i <= u_getIntPropertyMaxValue(p); ++i)
  {
    auto value = u_getPropertyValueName(p, i, U_LONG_PROPERTY_NAME);
    if (i == exact || (value && normalized(value).find(q) != string::npos))
      accepted.addAll(part.applyIntPropertyValue(p, i, e));
  }
  checked(e);
  out.retainAll(accepted);
}
} // namespace
bool matchesName(int cp, const string& folded)
{
  return containsName(cp, U_EXTENDED_CHAR_NAME, folded) || containsName(cp, U_CHAR_NAME_ALIAS, folded);
}
icu::UnicodeSet characters(const string& query, const string& blk, const string& scr, const string& cat,
                           bool emoji, bool all)
{
  profile::Scope timer(profile::stats.unicode);
  auto q = fold(query);
  int exact = parseCode(query);
  if (exact < 0 && (q.rfind("u+", 0) == 0 || q.rfind("0x", 0) == 0))
    throw std::invalid_argument("Code point range: U+0000 … U+10FFFF");
  UErrorCode e = U_ZERO_ERROR;
  icu::UnicodeSet out;
  if (exact >= 0)
    out.add(exact);
  else if (all)
    out.add(0, 0x10ffff);
  else
  {
    static const auto assigned = []()
    {
      UErrorCode status = U_ZERO_ERROR;
      icu::UnicodeSet set;
      set.applyIntPropertyValue(UCHAR_GENERAL_CATEGORY, U_UNASSIGNED, status).complement();
      checked(status);
      return set;
    }();
    out = assigned;
  }
  if (emoji)
  {
    icu::UnicodeSet set;
    out.retainAll(set.applyIntPropertyValue(UCHAR_EMOJI, 1, e));
    checked(e);
  }
  restrictProperty(out, UCHAR_BLOCK, blk);
  restrictProperty(out, UCHAR_SCRIPT, scr);
  restrictProperty(out, UCHAR_GENERAL_CATEGORY, cat);
  if (exact >= 0 || q.empty())
    return out;
  icu::UnicodeSet hits;
  for (int i = 0; i < out.getRangeCount(); ++i)
    for (int cp = out.getRangeStart(i), last = out.getRangeEnd(i); cp <= last; ++cp)
    {
      if (!(cp & 1023))
        profile::checkpoint();
      if (matchesName(cp, q))
        hits.add(cp);
    }
  return hits;
}
string fromCodes(const string& t)
{
  std::istringstream in(t);
  string out;
  for (string part; in >> part;)
  {
    if (part.rfind("U+", 0) == 0 || part.rfind("u+", 0) == 0 || part.rfind("0x", 0) == 0 ||
        part.rfind("0X", 0) == 0)
      part.erase(0, 2);
    int c;
    auto r = std::from_chars(part.data(), part.data() + part.size(), c, 16);
    if (r.ec != std::errc() || r.ptr != part.data() + part.size())
      throw std::invalid_argument("Use space-separated hexadecimal code points");
    out += utf8(c);
  }
  if (out.empty())
    throw std::invalid_argument("Enter code points");
  return out;
}
string changePoint(const string& t, int index, int delta)
{
  auto points = decode(t);
  int n = points.size();
  if (index < 0 || index >= n || index + delta < 0 || index + delta >= n)
    return t;
  if (!delta)
    points.erase(points.begin() + index);
  else
    std::swap(points[index], points[index + delta]);
  string result;
  for (auto p : points)
    result += utf8(p.cp);
  return result;
}
} // namespace explorer
