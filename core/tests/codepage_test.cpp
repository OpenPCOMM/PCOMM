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

TEST(codepage_two_byte_characters) {
  const CodePage& japan = *CodePage::find(939);
  CHECK(japan.double_byte() != nullptr);
  CHECK(CodePage::find(37)->double_byte() == nullptr);
  CHECK_EQ(japan.double_byte()->to_unicode(0x4040), U'\u3000');
  CHECK_EQ(japan.double_byte()->to_unicode(0x42c1), U'\uff21');
  CHECK_EQ(japan.double_byte()->to_unicode(0x4381), U'\u30a2');
  CHECK_EQ(japan.double_byte()->to_unicode(0x0040), U'\0');
  CHECK_EQ(japan.encode(U"AB\u30a2\u30a2C"),
           (Bytes{0xc1, 0xc2, 0x0e, 0x43, 0x81, 0x43, 0x81, 0x0f, 0xc3}));
  CHECK(japan.decode(japan.encode(U"AB\u65e5\u672c\u8a9eC")) == U"AB\u65e5\u672c\u8a9eC");
  CHECK(CodePage::find(933)->decode(CodePage::find(933)->encode(U"\ud55c\uad6d\uc5b4")) == U"\ud55c\uad6d\uc5b4");
  CHECK(CodePage::find(935)->decode(CodePage::find(935)->encode(U"\u4e2d\u6587")) == U"\u4e2d\u6587");
  CHECK(CodePage::find(937)->decode(CodePage::find(937)->encode(U"\u7e41\u9ad4")) == U"\u7e41\u9ad4");
  // Windows has a different character for the wave dash.
  CHECK(japan.double_byte()->from_unicode(U'\uff5e') == japan.double_byte()->from_unicode(U'\u301c'));
  // The newer Japanese page also has the kana that can start a sequence.
  CHECK_EQ(CodePage::find(1399)->double_byte()->to_unicode(0x4386), U'\u30ab');
}

TEST(codepage_two_byte_changes_back) {
  for (const int number : CodePage::numbers()) {
    const DoubleBytePage* const page = CodePage::find(number)->double_byte();
    for (int code = 0x4040; page != nullptr && code <= 0xfefe; ++code) {
      if (const char32_t character = page->to_unicode(static_cast<std::uint16_t>(code)); character != 0) {
        const auto back = page->from_unicode(character);
        CHECK(back && page->to_unicode(*back) == character);
      }
    }
  }
}
