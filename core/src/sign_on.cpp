// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sign_on.h"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <random>

#include "openpcomm/codepage.h"

namespace openpcomm {

namespace {

// ---------------------------------------------------------------------------
// DES. The tables are in FIPS 46-2. They count bits from 1, and bit 1 is the
// high bit.

constexpr std::uint8_t kInitial[64] = {
    58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4, 62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
    57, 49, 41, 33, 25, 17, 9,  1, 59, 51, 43, 35, 27, 19, 11, 3, 61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7};
constexpr std::uint8_t kExpansion[48] = {32, 1,  2,  3,  4,  5,  4,  5,  6,  7,  8,  9,  8,  9,  10, 11,
                                         12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21,
                                         22, 23, 24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1};
constexpr std::uint8_t kPermutation[32] = {16, 7, 20, 21, 29, 12, 28, 17, 1,  15, 23, 26, 5,  18, 31, 10,
                                           2,  8, 24, 14, 32, 27, 3,  9,  19, 13, 30, 6,  22, 11, 4,  25};
constexpr std::uint8_t kChoice1[56] = {57, 49, 41, 33, 25, 17, 9,  1,  58, 50, 42, 34, 26, 18, 10, 2,  59, 51, 43,
                                       35, 27, 19, 11, 3,  60, 52, 44, 36, 63, 55, 47, 39, 31, 23, 15, 7,  62, 54,
                                       46, 38, 30, 22, 14, 6,  61, 53, 45, 37, 29, 21, 13, 5,  28, 20, 12, 4};
constexpr std::uint8_t kChoice2[48] = {14, 17, 11, 24, 1,  5,  3,  28, 15, 6,  21, 10, 23, 19, 12, 4,
                                       26, 8,  16, 7,  27, 20, 13, 2,  41, 52, 31, 37, 47, 55, 30, 40,
                                       51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32};
constexpr std::uint8_t kShifts[16] = {1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1};
constexpr std::uint8_t kBoxes[8][64] = {
    {14, 4,  13, 1, 2,  15, 11, 8,  3,  10, 6,  12, 5,  9,  0, 7, 0,  15, 7,  4, 14, 2,  13, 1,  10, 6,  12, 11, 9,  5,  3, 8,
     4,  1,  14, 8, 13, 6,  2,  11, 15, 12, 9,  7,  3,  10, 5, 0, 15, 12, 8,  2, 4,  9,  1,  7,  5,  11, 3,  14, 10, 0,  6, 13},
    {15, 1,  8,  14, 6,  11, 3,  4,  9,  7, 2,  13, 12, 0, 5,  10, 3,  13, 4,  7, 15, 2,  8,  14, 12, 0, 1,  10, 6,  9,  11, 5,
     0,  14, 7,  11, 10, 4,  13, 1,  5,  8, 12, 6,  9,  3, 2,  15, 13, 8,  10, 1, 3,  15, 4,  2,  11, 6, 7,  12, 0,  5,  14, 9},
    {10, 0,  9,  14, 6, 3,  15, 5,  1,  13, 12, 7,  11, 4,  2,  8,  13, 7,  0,  9, 3, 4,  6,  10, 2,  8,  5,  14, 12, 11, 15, 1,
     13, 6,  4,  9,  8, 15, 3,  0,  11, 1,  2,  12, 5,  10, 14, 7,  1,  10, 13, 0, 6, 9,  8,  7,  4,  15, 14, 3,  11, 5,  2,  12},
    {7,  13, 14, 3, 0,  6,  9,  10, 1,  2, 8, 5,  11, 12, 4,  15, 13, 8,  11, 5, 6,  15, 0,  3,  4,  7, 2,  12, 1,  10, 14, 9,
     10, 6,  9,  0, 12, 11, 7,  13, 15, 1, 3, 14, 5,  2,  8,  4,  3,  15, 0,  6, 10, 1,  13, 8,  9,  4, 5,  11, 12, 7,  2,  14},
    {2,  12, 4,  1,  7,  10, 11, 6, 8,  5,  3,  15, 13, 0, 14, 9,  14, 11, 2,  12, 4, 7,  13, 1,  5, 0,  15, 10, 3,  9, 8, 6,
     4,  2,  1,  11, 10, 13, 7,  8, 15, 9,  12, 5,  6,  3, 0,  14, 11, 8,  12, 7,  1, 14, 2,  13, 6, 15, 0,  9,  10, 4, 5, 3},
    {12, 1,  10, 15, 9, 2,  6,  8,  0,  13, 3,  4,  14, 7,  5,  11, 10, 15, 4,  2, 7, 12, 9,  5,  6,  1,  13, 14, 0,  11, 3, 8,
     9,  14, 15, 5,  2, 8,  12, 3,  7,  0,  4,  10, 1,  13, 11, 6,  4,  3,  2,  12, 9, 5,  15, 10, 11, 14, 1,  7,  6,  0,  8, 13},
    {4,  11, 2,  14, 15, 0, 8,  13, 3,  12, 9, 7,  5,  10, 6, 1,  13, 0,  11, 7, 4,  9,  1,  10, 14, 3, 5,  12, 2,  15, 8, 6,
     1,  4,  11, 13, 12, 3, 7,  14, 10, 15, 6, 8,  0,  5,  9, 2,  6,  11, 13, 8, 1,  4,  10, 7,  9,  5, 0,  15, 14, 2,  3, 12},
    {13, 2,  8,  4, 6,  15, 11, 1,  10, 9,  3, 14, 5,  0,  12, 7,  1,  15, 13, 8, 10, 3, 7,  4,  12, 5,  6,  11, 0,  14, 9, 2,
     7,  11, 4,  1, 9,  12, 14, 2,  0,  6,  10, 13, 15, 3, 5,  8,  2,  1,  14, 7, 4,  10, 8, 13, 15, 12, 9,  0,  3,  5,  6, 11}};

/// Select bits of a number.
/// @param value  The number.
/// @param width  The number of bits in it.
/// @param table  The bit to take for each bit of the result.
template <std::size_t N>
std::uint64_t select(std::uint64_t value, int width, const std::uint8_t (&table)[N]) {
  std::uint64_t out = 0;
  for (const std::uint8_t bit : table) {
    out = out << 1 | (value >> (width - bit) & 1);
  }
  return out;
}

/// Do the opposite of the initial permutation.
std::uint64_t undo_initial(std::uint64_t value) {
  std::uint64_t out = 0;
  for (int i = 0; i < 64; ++i) {
    out |= (value >> (63 - i) & 1) << (64 - kInitial[i]);
  }
  return out;
}

std::uint64_t to_number(const Block8& block) {
  std::uint64_t out = 0;
  for (const std::uint8_t byte : block) {
    out = out << 8 | byte;
  }
  return out;
}

Block8 to_block(std::uint64_t value) {
  Block8 out;
  for (int i = 7; i >= 0; --i, value >>= 8) {
    out[i] = static_cast<std::uint8_t>(value);
  }
  return out;
}

Block8 operator^(Block8 left, const Block8& right) {
  for (std::size_t i = 0; i < left.size(); ++i) {
    left[i] ^= right[i];
  }
  return left;
}

// ---------------------------------------------------------------------------
// The steps of the substitutes

constexpr std::size_t kMaxName = 10;
constexpr std::uint8_t kBlank = 0x40;
constexpr Block8 kSequence = {0, 0, 0, 0, 0, 0, 0, 1};

/// Return a part of a text in EBCDIC with blanks at the end.
/// @param text   The ASCII text.
/// @param start  The first character to use.
Block8 ebcdic_block(const std::string& text, std::size_t start) {
  Block8 out;
  out.fill(kBlank);
  if (start < text.size()) {
    std::ranges::copy(CodePage::find(37)->encode(text.substr(start, out.size())), out.begin());
  }
  return out;
}

/// Encipher the user name with a part of the password (steps 1 to 4).
Block8 des_token(const Block8& user, const Block8& password) {
  Block8 mask;
  mask.fill(0x55);
  return des_encrypt(to_block(to_number(password ^ mask) << 1), user);
}

/// Change an ISO 8859-1 text to UTF-16 with the high byte first.
void append_utf16(Bytes& out, const std::string& text) {
  for (const char c : text) {
    append16(out, static_cast<unsigned char>(c));
  }
}

}  // namespace

Block8 des_encrypt(const Block8& key, const Block8& data) {
  constexpr std::uint32_t kHalfKey = 0x0fffffff;
  const std::uint64_t selected = select(to_number(key), 64, kChoice1);
  auto c = static_cast<std::uint32_t>(selected >> 28);
  auto d = static_cast<std::uint32_t>(selected & kHalfKey);
  const std::uint64_t start = select(to_number(data), 64, kInitial);
  auto left = static_cast<std::uint32_t>(start >> 32);
  auto right = static_cast<std::uint32_t>(start);
  for (const std::uint8_t shift : kShifts) {
    c = (c << shift | c >> (28 - shift)) & kHalfKey;
    d = (d << shift | d >> (28 - shift)) & kHalfKey;
    const std::uint64_t round_key = select(static_cast<std::uint64_t>(c) << 28 | d, 56, kChoice2);
    const std::uint64_t mixed = select(right, 32, kExpansion) ^ round_key;
    std::uint32_t substituted = 0;
    for (int box = 0; box < 8; ++box) {
      const auto six = static_cast<int>(mixed >> (42 - 6 * box) & 0x3f);
      // Bits 1 and 6 select the row. Bits 2 to 5 select the column.
      const int row = (six >> 4 & 2) | (six & 1);
      substituted = substituted << 4 | kBoxes[box][row * 16 + (six >> 1 & 15)];
    }
    const std::uint32_t next = left ^ static_cast<std::uint32_t>(select(substituted, 32, kPermutation));
    left = right;
    right = next;
  }
  return to_block(undo_initial(static_cast<std::uint64_t>(right) << 32 | left));
}

std::array<std::uint8_t, 20> sha1(ByteView message) {
  Bytes padded(message.begin(), message.end());
  padded.push_back(0x80);
  while (padded.size() % 64 != 56) {
    padded.push_back(0);
  }
  append(padded, to_block(static_cast<std::uint64_t>(message.size()) * 8));

  std::array<std::uint32_t, 5> hash = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
  for (std::size_t block = 0; block < padded.size(); block += 64) {
    std::array<std::uint32_t, 80> w;
    for (std::size_t i = 0; i < 16; ++i) {
      const std::size_t at = block + i * 4;
      w[i] = static_cast<std::uint32_t>(read16(padded, at)) << 16 | static_cast<std::uint32_t>(read16(padded, at + 2));
    }
    for (std::size_t i = 16; i < w.size(); ++i) {
      w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    auto [a, b, c, d, e] = hash;
    for (std::size_t i = 0; i < w.size(); ++i) {
      std::uint32_t mixed, constant;
      if (i < 20) {
        mixed = (b & c) | (~b & d);
        constant = 0x5a827999;
      } else if (i < 40) {
        mixed = b ^ c ^ d;
        constant = 0x6ed9eba1;
      } else if (i < 60) {
        mixed = (b & c) | (b & d) | (c & d);
        constant = 0x8f1bbcdc;
      } else {
        mixed = b ^ c ^ d;
        constant = 0xca62c1d6;
      }
      const std::uint32_t next = std::rotl(a, 5) + mixed + e + constant + w[i];
      e = d;
      d = c;
      c = std::rotl(b, 30);
      b = a;
      a = next;
    }
    hash[0] += a;
    hash[1] += b;
    hash[2] += c;
    hash[3] += d;
    hash[4] += e;
  }
  std::array<std::uint8_t, 20> out;
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = static_cast<std::uint8_t>(hash[i / 4] >> (24 - 8 * (i % 4)));
  }
  return out;
}

Bytes des_password_substitute(const std::string& user, const std::string& password, const SignOnSeeds& seeds) {
  if (user.empty() || user.size() > kMaxName || password.empty() || password.size() > kMaxName) {
    return {};
  }
  const std::string name = to_upper(user), secret = to_upper(password);
  Block8 folded = ebcdic_block(name, 0);
  const Block8 name_end = ebcdic_block(name, 8);
  if (name.size() > 8) {
    // The bits of the characters 9 and 10 change the two high bits of each
    // of the characters 1 to 8.
    for (int i = 0; i < 8; ++i) {
      folded[i] ^= static_cast<std::uint8_t>(name_end[i / 4] << (i % 4 * 2)) & 0xc0;
    }
  }
  Block8 token = des_token(folded, ebcdic_block(secret, 0));
  if (secret.size() > 8) {
    token = token ^ des_token(folded, ebcdic_block(secret, 8));
  }

  // Encipher the five blocks as a chain. The last result is the substitute.
  const Block8 counted = to_block(to_number(seeds.server) + 1);
  Block8 chain{};
  for (const Block8& block : {counted, seeds.client, ebcdic_block(name, 0) ^ counted, name_end ^ counted, kSequence}) {
    chain = des_encrypt(token, chain ^ block);
  }
  return Bytes(chain.begin(), chain.end());
}

Bytes sha_password_substitute(const std::string& user, const std::string& password, const SignOnSeeds& seeds) {
  constexpr std::size_t kMaxPassword = 128;
  if (user.empty() || user.size() > kMaxName || password.empty() || password.size() > kMaxPassword) {
    return {};
  }
  std::string padded = to_upper(user);
  padded.resize(kMaxName, ' ');
  Bytes name;
  append_utf16(name, padded);

  Bytes first = name;
  append_utf16(first, password);
  Bytes second;
  append(second, sha1(first));
  append(second, seeds.server);
  append(second, seeds.client);
  append(second, name);
  append(second, kSequence);
  const auto digest = sha1(second);
  return Bytes(digest.begin(), digest.end());
}

Block8 random_seed() {
#ifdef __APPLE__
  // The C++ library for Mac OS X 10.4 has no random_device.
  const auto device = arc4random;
#else
  std::random_device device;
#endif
  Block8 out;
  for (std::uint8_t& byte : out) {
    byte = static_cast<std::uint8_t>(device());
  }
  return out;
}

std::string to_upper(std::string text) {
  for (char& c : text) {
    if (c >= 'a' && c <= 'z') {
      c = static_cast<char>(c - 'a' + 'A');
    }
  }
  return text;
}

}  // namespace openpcomm
