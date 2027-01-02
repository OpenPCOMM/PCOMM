// SPDX-License-Identifier: AGPL-3.0-only
// A record of the data on a connection.
#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/codepage.h"

namespace openpcomm {

/// One item of a trace.
struct TraceEntry {
  enum class Kind : std::uint8_t { Sent, Received, Note };
  std::chrono::milliseconds time{};  ///< The time after the start of the trace.
  Kind kind = Kind::Note;
  Bytes data = {};        ///< The bytes, if the entry is for data. A secret byte is 0.
  std::vector<bool> secret = {};  ///< True for each secret byte. It is empty if there are none.
  std::string note = {};  ///< The text, if the entry is a note.
};

/// Keeps the last entries of a connection. The trace does not keep the
/// passwords that the session knows, but it can contain other private data.
/// Thus it starts only when the user asks for it.
class Trace {
 public:
  using Clock = std::chrono::steady_clock;

  /// Start or stop the trace. A start removes the old entries.
  void enable(bool enabled);
  /// Return true if the trace is on.
  bool enabled() const { return enabled_; }

  /// Add data to the trace. Nothing happens if the trace is off.
  /// @param kind  Sent or Received.
  /// @param data  The bytes.
  void add(TraceEntry::Kind kind, ByteView data);
  /// Add data that this side sent. Nothing happens if the trace is off.
  /// @param data    The bytes.
  /// @param secret  True for each byte that the trace must not show. It has
  ///                the size of the data.
  void add_sent(ByteView data, std::vector<bool> secret);
  /// Hide a text in the next data that this side sends.
  /// @param secret  The bytes, for example a password. Each place with
  ///                these bytes shows as asterisks.
  void hide(ByteView secret);
  /// Add a note to the trace. Nothing happens if the trace is off.
  void add(std::string note);

  /// Return the entries, from old to new.
  const std::deque<TraceEntry>& entries() const { return entries_; }
  /// Return the number of all entries since the start, also the removed ones.
  std::size_t total() const { return total_; }

  /// Return an entry as text, with hexadecimal bytes and characters.
  /// @param entry     The entry.
  /// @param codepage  The code page for the characters. nullptr for ASCII.
  static std::string format(const TraceEntry& entry, const CodePage* codepage);

 private:
  void push(TraceEntry entry);

  static constexpr std::size_t kMaxBytes = 4 * 1024 * 1024;
  bool enabled_ = false;
  Clock::time_point start_;
  std::deque<TraceEntry> entries_;
  std::vector<Bytes> secrets_;  ///< The texts to hide in the next sent data.
  std::size_t bytes_ = 0;
  std::size_t total_ = 0;
};

}  // namespace openpcomm
