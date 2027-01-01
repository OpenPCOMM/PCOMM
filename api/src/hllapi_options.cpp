// SPDX-License-Identifier: AGPL-3.0-only
// The options that function 9 sets.
#include <algorithm>
#include <utility>

#include "openpcomm/hllapi.h"

namespace openpcomm {

namespace {

/// An option without a value, and what it changes.
struct Option {
  std::string_view name;
  void (*set)(HllapiOptions& options);
};

using Options = HllapiOptions;

constexpr Option kOptions[] = {
    {"STRLEN", [](Options& o) { o.end_sign = false; }},
    {"STREOT", [](Options& o) { o.end_sign = true; }},
    {"SRCHALL", [](Options& o) { o.search_from = false; }},
    {"SRCHFROM", [](Options& o) { o.search_from = true; }},
    {"SRCHFRWD", [](Options& o) { o.search_back = false; }},
    {"SRCHBKWD", [](Options& o) { o.search_back = true; }},
    {"NOATTRB", [](Options& o) { o.attributes = Options::Attributes::Blank; }},
    {"ATTRB", [](Options& o) { o.attributes = Options::Attributes::Code; }},
    {"NULLATTRB", [](Options& o) { o.attributes = Options::Attributes::Null; }},
    {"FPAUSE", [](Options& o) { o.interrupt_pause = false; }},
    {"IPAUSE", [](Options& o) { o.interrupt_pause = true; }},
    {"NOQUIET", [](Options& o) { o.quiet = false; }},
    {"QUIET", [](Options& o) { o.quiet = true; }},
    {"AUTORESET", [](Options& o) { o.auto_reset = true; }},
    {"NORESET", [](Options& o) { o.auto_reset = false; }},
    {"CONLOG", [](Options& o) { o.jump = false; }},
    {"CONPHYS", [](Options& o) { o.jump = true; }},
    {"TWAIT", [](Options& o) { o.waiting = Options::Waiting::Timed; }},
    {"LWAIT", [](Options& o) { o.waiting = Options::Waiting::Long; }},
    {"NWAIT", [](Options& o) { o.waiting = Options::Waiting::None; }},
    {"NOEAB", [](Options& o) { o.extended = false; }},
    {"EAB", [](Options& o) { o.extended = true; }},
    {"NOXLATE", [](Options& o) { o.translate = false; }},
    {"XLATE", [](Options& o) { o.translate = true; }},
    {"BLANK", [](Options& o) { o.blank = true; }},
    {"NOBLANK", [](Options& o) { o.blank = false; }},
    {"CFGSIZE", [](Options& o) { o.configured_size = true; }},
    {"NOCFGSIZE", [](Options& o) { o.configured_size = false; }},
    {"DISPLAY", [](Options& o) { o.show_hidden = true; }},
    {"NODISPLAY", [](Options& o) { o.show_hidden = false; }},
    {"NOPUTEAB", [](Options& o) { o.put_extended = false; }},
    {"PUTEAB", [](Options& o) { o.put_extended = true; }},
    {"RETRY", [](Options& o) { o.retry = true; }},
    {"NORETRY", [](Options& o) { o.retry = false; }},
    {"SUPER_WRITE", [](Options& o) { o.sharing = ApiSharing::SuperWrite; }},
    {"WRITE_SUPER", [](Options& o) { o.sharing = ApiSharing::WriteSuper; }},
    {"WRITE_WRITE", [](Options& o) { o.sharing = ApiSharing::WriteWrite; }},
    {"WRITE_READ", [](Options& o) { o.sharing = ApiSharing::WriteRead; }},
    {"WRITE_NONE", [](Options& o) { o.sharing = ApiSharing::WriteNone; }},
    {"READ_WRITE", [](Options& o) { o.sharing = ApiSharing::ReadWrite; }},
    {"NOKEY", [](Options& o) { o.key.clear(); }},
    // These options are for languages with two bytes for a character, and for
    // a 25th row. They change nothing.
    {"NOEAD", [](Options&) {}},
    {"EAD", [](Options&) {}},
    {"NOSO", [](Options&) {}},
    {"SPACESO", [](Options&) {}},
    {"SO", [](Options&) {}},
    {"EXTEND_PS", [](Options&) {}},
    {"NOEXTEND_PS", [](Options&) {}},
};

/// Return the time for a character of the option TIMEOUT: 1 to 9, then J to N.
/// @return The seconds, or -1 if the character is not correct.
int timeout_of(char value) {
  constexpr int kStep = 30;
  if (value >= '0' && value <= '9') {
    return (value - '0') * kStep;
  }
  return value >= 'J' && value <= 'N' ? (value - 'J' + 10) * kStep : -1;
}

}  // namespace

/// Use one option.
/// @return False if it is not known.
bool HllapiOptions::set_one(const std::string& word) {
  constexpr std::string_view kKey = "KEY$", kTimeout = "TIMEOUT=", kEnd = "EOT=", kEscape = "ESC=";
  constexpr std::size_t kKeyLength = 8;
  std::string name = word;
  std::ranges::transform(name, name.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  if (name.starts_with(kKey)) {
    key = word.substr(kKey.size());
    return key.size() == kKeyLength;
  }
  if (name.starts_with(kTimeout) && name.size() == kTimeout.size() + 1) {
    const int time = timeout_of(name.back());
    timeout = std::max(time, 0);
    return time >= 0;
  }
  if (name.starts_with(kEnd) && name.size() == kEnd.size() + 1) {
    end = word.back();
    return true;
  }
  if (name.starts_with(kEscape) && name.size() == kEscape.size() + 1) {
    escape = word.back();
    return true;
  }
  const auto found = std::ranges::find(kOptions, std::string_view(name), &Option::name);
  if (found == std::end(kOptions)) {
    return false;
  }
  found->set(*this);
  return true;
}

bool HllapiOptions::set(std::string_view text, int& count) {
  const auto is_space = [](char c) { return c == ' ' || c == ',' || c == '\0'; };
  bool good = true;
  count = 0;
  for (std::size_t at = 0; at < text.size();) {
    if (is_space(text[at])) {
      ++at;
      continue;
    }
    const std::size_t start = at;
    while (at < text.size() && !is_space(text[at])) {
      ++at;
      // The character after the equal sign can be a comma or a blank.
      if (text[at - 1] == '=' && at < text.size()) {
        ++at;
      }
    }
    const bool known = set_one(std::string(text.substr(start, at - start)));
    good = good && known;
    count += known ? 1 : 0;
  }
  return good;
}

}  // namespace openpcomm
