// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/trace.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <utility>

namespace openpcomm {

void Trace::enable(bool enabled) {
  if (enabled && !enabled_) {
    entries_.clear();
    secrets_.clear();
    bytes_ = total_ = 0;
    start_ = Clock::now();
  }
  enabled_ = enabled;
}

/// Add an entry. Remove the oldest ones if the trace is too large.
void Trace::push(TraceEntry entry) {
  entry.time = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_);
  const auto cost = [](const TraceEntry& item) { return sizeof(item) + item.data.size() + item.note.size() + item.secret.size() / 8; };
  bytes_ += cost(entry);
  entries_.push_back(std::move(entry));
  ++total_;
  while (bytes_ > kMaxBytes && entries_.size() > 1) {
    bytes_ -= cost(entries_.front());
    entries_.pop_front();
  }
}

void Trace::add(TraceEntry::Kind kind, ByteView data) {
  if (!enabled_ || data.empty()) {
    return;
  }
  TraceEntry entry{.kind = kind, .data = Bytes(data.begin(), data.end())};
  if (kind == TraceEntry::Kind::Sent && !secrets_.empty()) {
    entry.secret.resize(data.size());
    for (const Bytes& secret : std::exchange(secrets_, {})) {
      // Look in the original data, because two secrets can overlap.
      const std::boyer_moore_horspool_searcher searcher(secret.begin(), secret.end());
      for (auto at = data.begin(); (at = std::search(at, data.end(), searcher)) != data.end(); ++at) {
        const auto start = at - data.begin();
        std::fill_n(entry.secret.begin() + start, secret.size(), true);
        std::fill_n(entry.data.begin() + start, secret.size(), std::uint8_t{0});
      }
    }
  }
  push(std::move(entry));
}

void Trace::add_sent(ByteView data, std::vector<bool> secret) {
  if (!enabled_ || data.empty()) {
    return;
  }
  TraceEntry entry{.kind = TraceEntry::Kind::Sent, .data = Bytes(data.begin(), data.end()), .secret = std::move(secret)};
  for (std::size_t i = 0; i < entry.data.size(); ++i) {
    entry.data[i] = entry.secret[i] ? std::uint8_t{0} : entry.data[i];
  }
  push(std::move(entry));
}

void Trace::hide(ByteView secret) {
  if (enabled_ && !secret.empty()) {
    secrets_.emplace_back(secret.begin(), secret.end());
  }
}

void Trace::add(std::string note) {
  if (enabled_) {
    push({.kind = TraceEntry::Kind::Note, .note = std::move(note)});
  }
}

std::string Trace::format(const TraceEntry& entry, const CodePage* codepage) {
  char buffer[64];
  const long long time = entry.time.count();
  const char* label = entry.kind == TraceEntry::Kind::Sent       ? "Sent"
                      : entry.kind == TraceEntry::Kind::Received ? "Received"
                                                                 : "Note";
  std::snprintf(buffer, sizeof buffer, "%lld.%03lld %s", time / 1000, time % 1000, label);
  std::string out = buffer;
  if (entry.kind == TraceEntry::Kind::Note) {
    return out + " " + entry.note + "\n";
  }
  out += " " + std::to_string(entry.data.size()) + " bytes\n";
  constexpr std::size_t kRow = 16;
  for (std::size_t start = 0; start < entry.data.size(); start += kRow) {
    std::snprintf(buffer, sizeof buffer, "  %04x ", static_cast<unsigned>(start));
    out += buffer;
    std::string text;
    for (std::size_t i = start; i < start + kRow; ++i) {
      if (i >= entry.data.size()) {
        out += "   ";
        continue;
      }
      if (i < entry.secret.size() && entry.secret[i]) {
        out += " **";
        text += '*';
        continue;
      }
      const std::uint8_t byte = entry.data[i];
      std::snprintf(buffer, sizeof buffer, " %02x", byte);
      out += buffer;
      const char32_t character = codepage != nullptr ? codepage->to_unicode(byte) : byte;
      text += character >= 0x20 && character < 0x7f ? static_cast<char>(character) : '.';
    }
    out += "  " + text + "\n";
  }
  return out;
}

}  // namespace openpcomm
