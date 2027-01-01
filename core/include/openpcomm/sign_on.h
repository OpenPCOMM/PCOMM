// SPDX-License-Identifier: AGPL-3.0-only
// Password substitutes for the automatic sign-on to an IBM i host
// (RFC 4777, section 5).
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// A block of 8 bytes: a key, a seed or a part of a message.
using Block8 = std::array<std::uint8_t, 8>;

/// The parts that make a password substitute.
struct SignOnSeeds {
  Block8 server{};
  Block8 client{};
};

/// Encipher one block with DES (FIPS 46-2).
/// @param key   The key. The low bit of each byte has no function.
/// @param data  The block.
Block8 des_encrypt(const Block8& key, const Block8& data);

/// Return the SHA-1 digest of a message (FIPS 180-1).
/// @param message  The bytes.
std::array<std::uint8_t, 20> sha1(ByteView message);

/// Make the DES password substitute. Hosts with the password level 0 or 1
/// use it. The case of the password has no effect.
/// @param user      The user name, 1 to 10 ASCII characters.
/// @param password  The password, 1 to 10 ASCII characters.
/// @param seeds     The random numbers of the host and of this side.
/// @return 8 bytes, or an empty list if a length is not correct.
Bytes des_password_substitute(const std::string& user, const std::string& password, const SignOnSeeds& seeds);

/// Make the SHA-1 password substitute. Hosts with the password level 2 or 3
/// use it. The case of the password is important.
/// @param user      The user name, 1 to 10 ASCII characters.
/// @param password  The password, 1 to 128 ISO 8859-1 characters.
/// @param seeds     The random numbers of the host and of this side.
/// @return 20 bytes, or an empty list if a length is not correct.
Bytes sha_password_substitute(const std::string& user, const std::string& password, const SignOnSeeds& seeds);

/// Return 8 random bytes from the operating system.
Block8 random_seed();

/// Change ASCII letters to uppercase.
std::string to_upper(std::string text);

}  // namespace openpcomm
