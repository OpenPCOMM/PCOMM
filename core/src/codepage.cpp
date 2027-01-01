// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/codepage.h"

#include <algorithm>

#include "codepage_tables.h"

namespace openpcomm {

CodePage::CodePage(int number, std::uint32_t charset_id, const std::uint16_t* unicode)
    : number_(number), charset_id_(charset_id), unicode_(unicode) {
  for (int byte = 0x40; byte < 0xff; ++byte) {
    if (unicode[byte] != 0) {
      // If two bytes have the same character, the first one wins.
      ebcdic_.emplace(unicode[byte], static_cast<std::uint8_t>(byte));
    }
  }
}

const std::vector<CodePage>& CodePage::all() {
  static const std::vector<CodePage> pages = [] {
    std::vector<CodePage> list;
    for (std::size_t i = 0; i < tables::kCodePageCount; ++i) {
      const tables::CodePageData& data = tables::kCodePages[i];
      list.push_back(CodePage(data.number, data.charset, data.unicode));
    }
    std::ranges::sort(list, {}, &CodePage::number_);
    return list;
  }();
  return pages;
}

const CodePage* CodePage::find(int number) {
  const auto& pages = all();
  const auto found = std::ranges::find(pages, number, &CodePage::number_);
  return found == pages.end() ? nullptr : &*found;
}

std::vector<int> CodePage::numbers() {
  std::vector<int> list;
  for (const CodePage& page : all()) {
    list.push_back(page.number_);
  }
  return list;
}

std::optional<std::uint8_t> CodePage::from_unicode(char32_t character) const {
  const auto found = ebcdic_.find(character);
  if (found == ebcdic_.end()) {
    return std::nullopt;
  }
  return found->second;
}

Bytes CodePage::encode(const std::string& text) const {
  constexpr std::uint8_t kSubstitute = 0x3f;
  Bytes out;
  for (const char c : text) {
    out.push_back(from_unicode(static_cast<unsigned char>(c)).value_or(kSubstitute));
  }
  return out;
}

char32_t apl_to_unicode(std::uint8_t byte) { return tables::kApl[byte]; }

}  // namespace openpcomm
