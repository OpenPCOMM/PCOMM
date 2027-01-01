// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/dde_topic.h"

#include <charconv>

#include "dde_data.h"
#include "openpcomm/ascii.h"

namespace openpcomm {

// ---------------------------------------------------------------------------
// DdeItem

std::optional<DdeItem> DdeItem::parse(std::string_view text) {
  DdeItem out;
  text = ascii::trim(text);
  const std::size_t open = text.find('(');
  out.name = std::string(ascii::trim(text.substr(0, open)));
  std::ranges::transform(out.name, out.name.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  if (open == std::string_view::npos) {
    return out;
  }
  if (!text.ends_with(')')) {
    return std::nullopt;
  }
  text = ascii::trim(text.substr(open + 1, text.size() - open - 2));
  while (!text.empty()) {
    Parameter& item = out.parameters.emplace_back();
    std::size_t end = 0;
    if (text.starts_with('"')) {
      item.quoted = true;
      for (end = 1; end < text.size(); ++end) {
        if (text[end] == '"') {
          // Two quotation marks are one in the text.
          if (end + 1 >= text.size() || text[end + 1] != '"') {
            break;
          }
          ++end;
        }
        item.text += text[end];
      }
      if (end == text.size()) {
        return std::nullopt;
      }
      ++end;
    } else {
      end = std::min(text.find(','), text.size());
      item.text = std::string(ascii::trim(text.substr(0, end)));
    }
    text = ascii::trim(text.substr(end));
    if (!text.empty()) {
      if (text.front() != ',') {
        return std::nullopt;
      }
      text = ascii::trim(text.substr(1));
    }
  }
  return out;
}

std::optional<int> DdeItem::number(std::size_t index) const {
  const std::string digits = text(index);
  int value = 0;
  const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), value);
  return result.ec == std::errc{} && result.ptr == digits.data() + digits.size() ? std::optional(value) : std::nullopt;
}

// ---------------------------------------------------------------------------
// DdeTopic

DdeAnswer DdeTopic::request(const std::string& text, int format) {
  if (format != kDdeText && format != kDdeStructure) {
    return {kDdeBadFormat};
  }
  const auto item = DdeItem::parse(text);
  return item ? get(*item, format) : DdeAnswer{kDdeError};
}

int DdeTopic::poke(const std::string& text, int format, ByteView data) {
  const auto item = DdeItem::parse(text);
  if (!item) {
    return kDdeError;
  }
  const bool good = format == kDdeText || format == kDdeStructure;
  return good ? set(*item, format, data) : item->name == "CONV" ? kDdeBadConversionFormat : kDdeBadFormat;
}

int DdeTopic::execute(const std::string&) { return kDdeError; }

/// Return the link of an item, or the end.
std::vector<DdeTopic::Link>::iterator DdeTopic::find(const std::string& text) {
  return std::ranges::find_if(links_, [&](const Link& link) { return ascii::same(link.text, text); });
}

int DdeTopic::advise(const std::string& text, int format, bool deferred, bool wants_answer) {
  constexpr int kActive = 1;
  if (format != kDdeText && format != kDdeStructure) {
    return kDdeBadFormat;
  }
  const auto item = DdeItem::parse(text);
  if (!item) {
    return kDdeError;
  }
  if (find(text) != links_.end()) {
    return kActive;
  }
  Link link{.text = text, .item = *item, .format = format, .deferred = deferred, .wants_answer = wants_answer};
  const int code = start(link);
  if (code == kDdeOk) {
    links_.push_back(std::move(link));
  }
  return code;
}

int DdeTopic::unadvise(const std::string& text) {
  constexpr int kNotStarted = 1;
  const auto found = find(text);
  if (found == links_.end() && !(text.empty() && !links_.empty())) {
    return kNotStarted;
  }
  for (auto link = text.empty() ? links_.begin() : found; link != links_.end();) {
    const Link old = std::move(*link);
    link = links_.erase(link);
    stop(old);
    if (!text.empty()) {
      break;
    }
  }
  return kDdeOk;
}

void DdeTopic::answered(const std::string& text) {
  if (const auto link = find(text); link != links_.end()) {
    link->waiting = false;
  }
}

std::vector<DdeNotice> DdeTopic::poll() {
  std::vector<DdeNotice> out;
  if (links_.empty()) {
    return out;
  }
  look();
  for (Link& link : links_) {
    if (link.waiting) {
      continue;
    }
    if (auto data = next(link)) {
      out.push_back({link.text, link.format, link.wants_answer, link.deferred ? std::nullopt : std::move(data)});
      link.waiting = link.wants_answer;
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// Functions

int convert_for_dde(DdeSystem& system, ByteView data, int number) {
  constexpr std::size_t kNameSize = 256;
  constexpr int kToHost = 1, kFromHost = 2;
  DdeReader reader(data);
  const std::string source = reader.text(kNameSize), target = reader.text(kNameSize);
  const int direction = reader.byte();
  const auto length = static_cast<std::size_t>(reader.word()), space = static_cast<std::size_t>(reader.word());
  if (!reader.good() || (direction != kToHost && direction != kFromHost)) {
    return kDdeBadConversion;
  }
  const CodePage* const host = CodePage::find(number);
  const auto text = system.read_shared(source, length);
  if (!text || host == nullptr) {
    return kDdeConversionError;
  }
  if (length > space) {
    return kDdeNoSpace;
  }
  Bytes out;
  for (const std::uint8_t byte : *text) {
    constexpr std::uint8_t kSubstitute = 0x3f;
    if (direction == kToHost) {
      out.push_back(host->from_unicode(system.code_page().to_unicode(byte)).value_or(kSubstitute));
    } else {
      system.code_page().append(out, host->to_unicode(byte));
    }
  }
  return system.write_shared(target, out) ? kDdeOk : kDdeConversionError;
}

/// The names of the applications, for 32-bit and for 16-bit programs.
static constexpr std::string_view kApplications[] = {"IBM327032", "IBM525032", "IBM3270", "IBM5250"};

bool is_dde_application(std::string_view name) {
  return std::ranges::any_of(kApplications, [&](std::string_view item) { return ascii::same(item, name); });
}

std::string dde_application(SessionType type, bool old) {
  const bool is_5250 = type == SessionType::Display5250 || type == SessionType::Printer5250;
  return std::string(kApplications[(old ? 2 : 0) + (is_5250 ? 1 : 0)]);
}

std::vector<std::string> dde_topics(const std::vector<ApiSession>& sessions) {
  std::vector<std::string> out = {"System"};
  for (const ApiSession& session : sessions) {
    out.push_back(std::string("Session") + session.letter);
  }
  return out;
}

}  // namespace openpcomm
