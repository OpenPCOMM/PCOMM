// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/trace.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace openpcomm {

void Trace::enable(bool enabled) {
  if (enabled && !enabled_) {
    entries_.clear();
    bytes_ = total_ = 0;
    start_ = Clock::now();
  }
  enabled_ = enabled;
}

/// Add an entry. Remove the oldest ones if the trace is too large.
void Trace::push(TraceEntry entry) {
  entry.time = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_);
  const auto cost = [](const TraceEntry& item) { return sizeof(item) + item.data.size() + item.note.size(); };
  bytes_ += cost(entry);
  entries_.push_back(std::move(entry));
  ++total_;
  while (bytes_ > kMaxBytes && entries_.size() > 1) {
    bytes_ -= cost(entries_.front());
    entries_.pop_front();
  }
}

void Trace::add(TraceEntry::Kind kind, ByteView data) {
  if (enabled_ && !data.empty()) {
    push({{}, kind, Bytes(data.begin(), data.end()), {}});
  }
}

void Trace::add(std::string note) {
  if (enabled_) {
    push({{}, TraceEntry::Kind::Note, {}, std::move(note)});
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
