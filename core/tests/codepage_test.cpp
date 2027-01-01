// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/codepage.h"

#include "test.h"

using namespace openpcomm;

TEST(codepage_known_characters) {
  const CodePage* us = CodePage::find(37);
  CHECK(us != nullptr);
  CHECK_EQ(us->to_unicode(0xc1), U'A');
  CHECK_EQ(us->to_unicode(0xad), U'\u00dd');
  CHECK_EQ(CodePage::find(1047)->to_unicode(0xad), U'[');
  // The euro sign replaces the currency sign in the pages from 1140.
  CHECK_EQ(us->to_unicode(0x9f), U'\u00a4');
  CHECK_EQ(CodePage::find(1140)->to_unicode(0x9f), U'\u20ac');
  CHECK_EQ(us->encode("Az09"), (Bytes{0xc1, 0xa9, 0xf0, 0xf9}));
  CHECK(!us->from_unicode(U'\u20ac').has_value());
  CHECK(CodePage::find(99999) == nullptr);
}

TEST(codepage_changes_back) {
  CHECK(CodePage::numbers().size() >= 30);
  for (const int number : CodePage::numbers()) {
    const CodePage& page = *CodePage::find(number);
    for (int byte = 0x40; byte < 0xff; ++byte) {
      const char32_t character = page.to_unicode(static_cast<std::uint8_t>(byte));
      if (character != 0) {
        // Two bytes can have the same character. The result must then show
        // the same character again.
        const auto back = page.from_unicode(character);
        CHECK(back.has_value() && page.to_unicode(*back) == character);
      }
    }
    for (char32_t character = U'0'; character <= U'9'; ++character) {
      CHECK_EQ(+page.from_unicode(character).value_or(0), 0xf0 + static_cast<int>(character - U'0'));
    }
  }
}

TEST(apl_line_drawing) {
  CHECK_EQ(apl_to_unicode(0xc5), U'\u250c');
  CHECK_EQ(apl_to_unicode(0xa2), U'\u2500');
}
