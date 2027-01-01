// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/true_type.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace openpcomm {

namespace {

constexpr std::size_t kHeader = 12, kEntry = 16;  // The sizes in the table directory.

/// Read a 32-bit number, high byte first.
std::uint32_t read32(ByteView data, std::size_t at) {
  return static_cast<std::uint32_t>(read16(data, at)) << 16 | static_cast<std::uint32_t>(read16(data, at + 2));
}

/// Add a 32-bit number, high byte first.
void append32(Bytes& out, std::uint32_t value) {
  append16(out, static_cast<int>(value >> 16));
  append16(out, static_cast<int>(value & 0xffff));
}

/// Return the checksum of a table.
std::uint32_t checksum(ByteView data) {
  std::uint32_t sum = 0;
  for (std::size_t i = 0; i < data.size(); ++i) {
    sum += static_cast<std::uint32_t>(data[i]) << (24 - 8 * (i % 4));
  }
  return sum;
}

/// Return the numbers of the glyphs that are the parts of a glyph.
/// @param outline  The data of the glyph.
std::vector<int> parts_of(ByteView outline) {
  std::vector<int> out;
  // A negative number of lines is the sign of a glyph with parts.
  if (outline.size() < 10 || (outline[0] & 0x80) == 0) {
    return out;
  }
  int flags = 0x20;
  for (std::size_t at = 10; (flags & 0x20) != 0 && at + 4 <= outline.size();) {
    flags = read16(outline, at);
    out.push_back(read16(outline, at + 2));
    at += 4 + ((flags & 0x01) != 0 ? 4 : 2);
    at += (flags & 0x08) != 0 ? 2 : (flags & 0x40) != 0 ? 4 : (flags & 0x80) != 0 ? 8 : 0;
  }
  return out;
}

}  // namespace

ByteView TrueTypeFont::table(std::string_view name) const {
  const int count = read16(data_, directory_ + 4);
  for (int i = 0; i < count; ++i) {
    const std::size_t entry = directory_ + kHeader + kEntry * static_cast<std::size_t>(i);
    if (entry + kEntry > data_.size()) {
      break;
    }
    if (std::equal(name.begin(), name.end(), &data_[entry])) {
      const std::size_t at = read32(data_, entry + 8), size = read32(data_, entry + 12);
      return at > data_.size() || size > data_.size() - at ? ByteView{} : ByteView(data_).subspan(at, size);
    }
  }
  return {};
}

std::optional<TrueTypeFont> TrueTypeFont::read(Bytes data) {
  constexpr std::uint32_t kCollection = 0x74746366;  // "ttcf"
  std::size_t directory = 0;
  if (data.size() >= kHeader + 4 && read32(data, 0) == kCollection) {
    directory = read32(data, kHeader);
  }
  if (data.size() < kHeader || directory > data.size() - kHeader || read32(data, directory) != 0x00010000) {
    return std::nullopt;
  }
  TrueTypeFont out(std::move(data));
  out.directory_ = directory;
  const ByteView maxp = out.table("maxp"), os2 = out.table("OS/2");
  out.head_ = out.table("head");
  out.hhea_ = out.table("hhea");
  out.hmtx_ = out.table("hmtx");
  out.loca_ = out.table("loca");
  out.glyf_ = out.table("glyf");
  if (out.head_.size() < 54 || out.hhea_.size() < 36 || maxp.size() < 6) {
    return std::nullopt;
  }
  // Bit 1 of the license data, without bits 2 and 3, does not permit a copy.
  if (os2.size() >= 10 && (read16(os2, 8) & 0x0e) == 0x02) {
    return std::nullopt;
  }
  out.units_ = read16(out.head_, 18);
  out.long_ = read16(out.head_, 50) != 0;
  out.glyphs_ = read16(maxp, 4);
  out.widths_ = read16(out.hhea_, 34);
  const std::size_t places = static_cast<std::size_t>(out.glyphs_ + 1) * (out.long_ ? 4 : 2);
  const bool good = out.units_ > 0 && out.glyphs_ > 0 && out.widths_ > 0 && out.loca_.size() >= places &&
                    out.hmtx_.size() >= static_cast<std::size_t>(out.widths_) * 4 && out.find_characters();
  return good ? std::optional(std::move(out)) : std::nullopt;
}

/// Find the table that changes Unicode to glyphs.
/// @return False if the font does not have one that the program can read.
bool TrueTypeFont::find_characters() {
  const ByteView cmap = table("cmap");
  const int count = cmap.size() < 4 ? 0 : read16(cmap, 2);
  for (const int wanted : {12, 4}) {
    for (int i = 0; i < count && 12 + 8 * static_cast<std::size_t>(i) <= cmap.size(); ++i) {
      const std::size_t entry = 4 + 8 * static_cast<std::size_t>(i);
      const int platform = read16(cmap, entry), encoding = read16(cmap, entry + 2);
      const std::size_t at = read32(cmap, entry + 4);
      const bool unicode = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
      if (unicode && at + 16 <= cmap.size() && read16(cmap, at) == wanted) {
        map_ = cmap.subspan(at);
        return true;
      }
    }
  }
  return false;
}

int TrueTypeFont::glyph(char32_t character) const {
  int out = 0;
  if (read16(map_, 0) == 12) {
    const std::size_t groups = std::min<std::size_t>(read32(map_, 12), (map_.size() - 16) / 12);
    for (std::size_t i = 0; i < groups && out == 0; ++i) {
      const std::size_t at = 16 + 12 * i;
      const std::uint32_t first = read32(map_, at);
      if (character >= first && character <= read32(map_, at + 4)) {
        out = static_cast<int>(read32(map_, at + 8) + (character - first));
      }
    }
  } else if (character < 0x10000) {
    // Format 4 has four lists: last characters, first characters, steps and
    // places in a list of glyphs.
    const int code = static_cast<int>(character);
    const std::size_t size = static_cast<std::size_t>(read16(map_, 6));
    for (std::size_t i = 0; i < size && 16 + 4 * size <= map_.size(); i += 2) {
      if (code > read16(map_, 14 + i)) {
        continue;
      }
      const int first = read16(map_, 16 + size + i), step = read16(map_, 16 + 2 * size + i);
      const std::size_t place = 16 + 3 * size + i;
      const int offset = read16(map_, place);
      if (code < first) {
        break;
      }
      if (offset == 0) {
        out = (code + step) & 0xffff;
      } else if (const std::size_t at = place + offset + 2 * static_cast<std::size_t>(code - first); at + 2 <= map_.size()) {
        out = read16(map_, at);
        out = out == 0 ? 0 : (out + step) & 0xffff;
      }
      break;
    }
  }
  return out < glyphs_ ? out : 0;
}

int TrueTypeFont::width(int glyph) const {
  return scaled(read16(hmtx_, static_cast<std::size_t>(std::clamp(glyph, 0, widths_ - 1)) * 4));
}

std::array<int, 4> TrueTypeFont::box() const {
  std::array<int, 4> out{};
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = scaled(signed16(head_.data(), 36 + 2 * i));
  }
  return out;
}

/// Return the shape of a glyph.
ByteView TrueTypeFont::outline(int glyph) const {
  const auto place = [this](std::size_t at) {
    return long_ ? std::size_t{read32(loca_, at * 4)} : static_cast<std::size_t>(read16(loca_, at * 2)) * 2;
  };
  const std::size_t first = place(static_cast<std::size_t>(glyph)), end = place(static_cast<std::size_t>(glyph) + 1);
  return first >= end || end > glyf_.size() ? ByteView{} : glyf_.subspan(first, end - first);
}

Bytes TrueTypeFont::subset(std::set<int> glyphs) const {
  glyphs.insert(0);
  std::vector<int> open(glyphs.begin(), glyphs.end());
  while (!open.empty()) {
    const int next = open.back();
    open.pop_back();
    for (const int part : parts_of(outline(next))) {
      if (part < glyphs_ && glyphs.insert(part).second) {
        open.push_back(part);
      }
    }
  }
  Bytes shapes, places;
  for (int i = 0; i < glyphs_; ++i) {
    append32(places, static_cast<std::uint32_t>(shapes.size()));
    if (glyphs.contains(i)) {
      append(shapes, outline(i));
      shapes.resize((shapes.size() + 3) / 4 * 4);
    }
  }
  append32(places, static_cast<std::uint32_t>(shapes.size()));
  Bytes head(head_.begin(), head_.end());
  head[50] = 0;
  head[51] = 1;  // The places have 32 bits.

  // The names must be in this order.
  std::vector<std::pair<std::string_view, ByteView>> tables;
  for (const std::string_view name : {"cvt ", "fpgm", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "prep"}) {
    const ByteView content = name == "glyf" ? ByteView(shapes)
                             : name == "head" ? ByteView(head)
                             : name == "loca" ? ByteView(places)
                                              : table(name);
    if (!content.empty()) {
      tables.emplace_back(name, content);
    }
  }
  const int count = static_cast<int>(tables.size());
  int power = 1, shift = 0;
  for (; power * 2 <= count; power *= 2) {
    ++shift;
  }
  Bytes out;
  append32(out, 0x00010000);
  for (const int value : {count, power * 16, shift, (count - power) * 16}) {
    append16(out, value);
  }
  std::size_t at = kHeader + kEntry * tables.size();
  for (const auto& [name, content] : tables) {
    out.insert(out.end(), name.begin(), name.end());
    append32(out, checksum(content));
    append32(out, static_cast<std::uint32_t>(at));
    append32(out, static_cast<std::uint32_t>(content.size()));
    at += (content.size() + 3) / 4 * 4;
  }
  for (const auto& [name, content] : tables) {
    append(out, content);
    out.resize((out.size() + 3) / 4 * 4);
  }
  return out;
}

}  // namespace openpcomm
