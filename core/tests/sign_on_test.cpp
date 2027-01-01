// SPDX-License-Identifier: AGPL-3.0-only
// The expected bytes are the examples of FIPS 180-1 and RFC 4777.
#include "openpcomm/sign_on.h"

#include <algorithm>

#include "host_script.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

/// Return a block from the notation of the scripts.
Block8 block(const std::string& text) {
  Block8 out{};
  std::ranges::copy(bytes(text), out.begin());
  return out;
}

/// Return a digest of an ASCII text as a byte list.
Bytes digest(const std::string& text) {
  const auto out = sha1(Bytes(text.begin(), text.end()));
  return Bytes(out.begin(), out.end());
}

}  // namespace

TEST(sha1_examples) {
  CHECK_EQ(digest("abc"), bytes("a9 99 3e 36 47 06 81 6a ba 3e 25 71 78 50 c2 6c 9c d0 d8 9d"));
  CHECK_EQ(digest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
           bytes("84 98 3e 44 1c 3b d2 6e ba ae 4a a1 f9 51 29 e5 e5 46 70 f1"));
  CHECK_EQ(digest(""), bytes("da 39 a3 ee 5e 6b 4b 0d 32 55 bf ef 95 60 18 90 af d8 07 09"));
}

TEST(des_password) {
  CHECK_EQ(des_password_substitute("USER123", "ABCDEFG",
                                   {block("7d 4c 23 19 f2 80 04 b2"), block("08 be f6 62 d8 51 f4 b1")}),
           bytes("5a 58 bd 50 e4 dd 9b 5f"));
  const SignOnSeeds seeds = {block("7d 3e 48 8f 18 08 04 04"), block("4e 41 42 33 4e 41 42 33")};
  CHECK_EQ(des_password_substitute("DUMMYUSR", "DUMMYPW", seeds), bytes("df b0 40 2f 22 ab a3 ba"));
  CHECK_EQ(des_password_substitute("dummyusr", "dummypw", seeds), bytes("df b0 40 2f 22 ab a3 ba"));
  // The characters 9 and 10 of each text have an effect.
  CHECK_EQ(des_password_substitute("DUMMYUSER1", "DUMMYPWD12", seeds).size(), 8u);
  CHECK(des_password_substitute("DUMMYUSER1", "DUMMYPWD12", seeds) !=
        des_password_substitute("DUMMYUSER2", "DUMMYPWD12", seeds));
  CHECK(des_password_substitute("DUMMYUSER1", "DUMMYPWD12", seeds) !=
        des_password_substitute("DUMMYUSER1", "DUMMYPWD13", seeds));
  CHECK_EQ(des_password_substitute("DUMMYUSR", "ELEVENCHARS", seeds), Bytes{});
}

TEST(sha_password) {
  const SignOnSeeds seeds = {block("3e 3a 71 c7 87 95 e5 f5"), block("b1 c8 06 d5 d3 77 d9 94")};
  CHECK_EQ(sha_password_substitute("USER123", "AbCdEfGh123?+", seeds),
           bytes("e7 fa b5 f0 34 be da 42 e9 1f 43 9d d0 75 32 a2 41 40 e3 dd"));
  CHECK_EQ(sha_password_substitute("USER123", "", seeds), Bytes{});
}
