// SPDX-License-Identifier: AGPL-3.0-only
// The header of a message has 10 bytes: the length, X'D0', the type and the
// chain flags, the number of the command, the length of the object and its
// code.
#include "openpcomm/ddm.h"

#include "openpcomm/codepage.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

constexpr std::uint8_t kMagic = 0xd0;
constexpr int kCommand = 1;
constexpr int kObject = 3;
constexpr std::uint8_t kChained = 0x40;
constexpr std::uint8_t kSameNumber = 0x10;
constexpr std::size_t kHeader = 6;
constexpr std::size_t kObjectHeader = 4;
constexpr std::size_t kSegment = 0x7fff;  ///< The longest part of a message, with its length.

const CodePage& ddm_page() { return *CodePage::find(500); }

/// Read a number with the high byte first.
std::uint64_t read_number(ByteView data) {
  std::uint64_t out = 0;
  for (const auto byte : data) {
    out = out << 8 | byte;
  }
  return out;
}

}  // namespace

void DdmWriter::start(Ddm code, int type) {
  finish_message();
  if (type == kCommand) {
    ++number_;
  }
  if (message_ != out_.size()) {
    // The message before this one is not the last one.
    out_[message_ + 3] |= kChained | (type == kObject ? kSameNumber : 0);
  }
  message_ = out_.size();
  out_.insert(out_.end(), {0, 0, kMagic, static_cast<std::uint8_t>(type)});
  append16(out_, number_);
  append16(out_, 0);
  append16(out_, static_cast<int>(code));
}

void DdmWriter::put_length(std::size_t at) {
  const std::size_t length = out_.size() - at;
  out_[at] = static_cast<std::uint8_t>(length >> 8);
  out_[at + 1] = static_cast<std::uint8_t>(length);
}

/// Write the lengths of the last message. A message that is too long gets an
/// object header with a longer length, and it becomes more than one segment.
void DdmWriter::finish_message() {
  if (message_ == out_.size()) {
    return;
  }
  const std::size_t object = message_ + kHeader;
  if (out_.size() - message_ <= kSegment) {
    put_length(object);
    put_length(message_);
    return;
  }
  const std::uint64_t length = out_.size() - object - kObjectHeader;
  const std::uint8_t extended[] = {static_cast<std::uint8_t>(length >> 24), static_cast<std::uint8_t>(length >> 16),
                                   static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(length)};
  out_[object] = 0x80;
  out_[object + 1] = kObjectHeader + sizeof extended;
  out_.insert(out_.begin() + static_cast<std::ptrdiff_t>(object + kObjectHeader), std::begin(extended), std::end(extended));

  const Bytes whole(out_.begin() + static_cast<std::ptrdiff_t>(message_), out_.end());
  out_.resize(message_);
  // The first segment contains the two bytes for its own length.
  for (std::size_t at = 2; at < whole.size();) {
    const std::size_t part = std::min(whole.size() - at, kSegment - 2);
    const bool last = at + part == whole.size();
    append16(out_, static_cast<int>(part + 2) | (last ? 0 : 0x8000));
    append(out_, ByteView(whole).subspan(at, part));
    at += part;
  }
}

DdmWriter& DdmWriter::command(Ddm code) {
  start(code, kCommand);
  return *this;
}

DdmWriter& DdmWriter::object(Ddm code) {
  start(code, kObject);
  return *this;
}

DdmWriter& DdmWriter::bytes(Ddm code, ByteView value) {
  append16(out_, static_cast<int>(value.size() + kObjectHeader));
  append16(out_, static_cast<int>(code));
  return data(value);
}

DdmWriter& DdmWriter::number(Ddm code, std::uint64_t value, int size) {
  Bytes list;
  while (size-- > 0) {
    list.push_back(static_cast<std::uint8_t>(value >> 8 * size));
  }
  return bytes(code, list);
}

DdmWriter& DdmWriter::text(Ddm code, std::string_view value) {
  return bytes(code, ddm_page().encode(std::string(value)));
}

DdmWriter& DdmWriter::begin(Ddm code) {
  begun_ = out_.size();
  append16(out_, 0);
  append16(out_, static_cast<int>(code));
  return *this;
}

DdmWriter& DdmWriter::end() {
  put_length(begun_);
  return *this;
}

DdmWriter& DdmWriter::data(ByteView value) {
  append(out_, value);
  return *this;
}

Bytes DdmWriter::take() {
  finish_message();
  Bytes out = std::move(out_);
  *this = {};
  return out;
}

/// Put the segments of the next message together.
/// @param used  Gets the number of bytes of the segments.
/// @return The message without the two bytes for its length, or no value if
///         it is not complete.
std::optional<Bytes> DdmReader::take_segments(std::size_t& used) const {
  Bytes out;
  for (std::size_t at = at_;;) {
    if (buffer_.size() - at < 2) {
      return std::nullopt;
    }
    const int field = read16(buffer_, at);
    const auto length = static_cast<std::size_t>(field & 0x7fff);
    if (length < 2 || buffer_.size() - at < length) {
      return std::nullopt;
    }
    append(out, ByteView(buffer_).subspan(at + 2, length - 2));
    at += length;
    if ((field & 0x8000) == 0) {
      used = at - at_;
      return out;
    }
  }
}

std::optional<DdmMessage> DdmReader::next() {
  if (!failed_ && buffer_.size() - at_ >= 3 && buffer_[at_ + 2] != kMagic) {
    failed_ = true;
  }
  std::size_t used = 0;
  const auto message = failed_ ? std::nullopt : take_segments(used);
  if (!message) {
    // Keep only the data that is not read.
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(at_));
    at_ = 0;
    return std::nullopt;
  }
  at_ += used;
  const std::size_t object = kHeader - 2;
  if (message->size() < object + kObjectHeader) {
    failed_ = true;
    return std::nullopt;
  }
  const int length = read16(*message, object);
  // A long object has more bytes for its length.
  const std::size_t start = object + ((length & 0x8000) != 0 ? length & 0x7fff : static_cast<int>(kObjectHeader));
  if (start > message->size() || start < object + kObjectHeader) {
    failed_ = true;
    return std::nullopt;
  }
  return DdmMessage{.code = static_cast<Ddm>(read16(*message, object + 2)),
                    .data = Bytes(message->begin() + static_cast<std::ptrdiff_t>(start), message->end()),
                    .more = ((*message)[1] & kChained) != 0};
}

DdmParameters::DdmParameters(ByteView data) {
  while (data.size() >= kObjectHeader) {
    const auto length = static_cast<std::size_t>(read16(data, 0));
    if (length < kObjectHeader || length > data.size()) {
      return;
    }
    values_.emplace(static_cast<Ddm>(read16(data, 2)), data.subspan(kObjectHeader, length - kObjectHeader));
    data = data.subspan(length);
  }
}

ByteView DdmParameters::get(Ddm code) const {
  const auto found = values_.find(code);
  return found == values_.end() ? ByteView() : found->second;
}

std::uint64_t DdmParameters::number(Ddm code) const { return read_number(get(code)); }

std::string DdmParameters::text(Ddm code) const {
  std::string out;
  for (const auto byte : get(code)) {
    append_utf8(out, ddm_page().to_unicode(byte));
  }
  out.erase(out.find_last_not_of(' ') + 1);
  return out;
}

}  // namespace openpcomm
