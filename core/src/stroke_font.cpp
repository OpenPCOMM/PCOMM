// SPDX-License-Identifier: AGPL-3.0-only
// The shapes of the characters are new, and not from a different font.
#include "openpcomm/stroke_font.h"

#include <string_view>

namespace openpcomm {

namespace {

// Each point has two digits: x from 0 to 8, and y from 0 to F. A space
// starts a new line. The baseline is y = 4. Capital letters end at D, and
// small letters at A.
constexpr std::string_view kShapes[] = {
    "",                                              // Space
    "4D47 4544",                                     // !
    "2D2A 6D6A",                                     // "
    "2C25 6C65 1A7A 1777",                           // #
    "7B6C2C1B1A29687776652516 4E43",                 // $
    "7D14 1D3D3B1B1D 5777755557",                    // %
    "742A2C3D4D5C5A1715244478",                      // &
    "4D4A",                                          // '
    "5E3B3652",                                      // (
    "3E5B5632",                                      // )
    "4B45 1A76 167A",                                // *
    "4B45 1878",                                     // +
    "45444332",                                      // ,
    "1878",                                          // -
    "4544",                                          // .
    "7D14",                                          // /
    "2D6D7C756424151C2D 166B",                       // 0
    "2B4D44 2464",                                   // 1
    "1B1C2D6D7C7A1474",                              // 2
    "1C2D6D7C7A69 39697875642415",                   // 3
    "6D64 6D1777",                                   // 4
    "7D1D1939697875642415",                          // 5
    "6C5D2D1C1524647578692918",                      // 6
    "1D7D7B3734",                                    // 7
    "2D6D7C7A692918152464757869 291A1C2D",           // 8
    "7968281A1C2D6D7C75642415",                      // 9
    "4A49 4645",                                     // :
    "4A49 45444332",                                 // ;
    "6C1864",                                        // <
    "1A7A 1676",                                     // =
    "2C7824",                                        // >
    "1B1C2D6D7C7A4847 4544",                         // ?
    "6A3A29263555666A 6676 767C6D2D1C152464",        // @
    "14194D7974 1878",                               // A
    "141D6D7C7A6978756414 1969",                     // B
    "7C6D2D1C15246475",                              // C
    "141D5D7B765414",                                // D
    "7D1D1474 1959",                                 // E
    "7D1D14 1959",                                   // F
    "7C6D2D1C152464757848",                          // G
    "1D14 7D74 1979",                                // H
    "2D6D 4D44 2464",                                // I
    "4D7D 6D65542415",                               // J
    "1D14 7D18 3A74",                                // K
    "1D1474",                                        // L
    "141D487D74",                                    // M
    "141D747D",                                      // N
    "2D6D7C756424151C2D",                            // O
    "141D6D7C7A6919",                                // P
    "2D6D7C756424151C2D 4773",                       // Q
    "141D6D7C7A6919 4974",                           // R
    "7C6D2D1C1A29697875642415",                      // S
    "1D7D 4D44",                                     // T
    "1D152464757D",                                  // U
    "1D447D",                                        // V
    "1D244A647D",                                    // W
    "1D74 7D14",                                     // X
    "1D487D 4844",                                   // Y
    "1D7D1474",                                      // Z
    "6E3E3262",                                      // [
    "1D74",                                          // Backslash
    "2E5E5222",                                      // ]
    "1A4D7A",                                        // ^
    "0282",                                          // _
    "3D5B",                                          // `
    "2A6A7974 78281715245476",                       // a
    "1D14 184A5A7975544416",                         // b
    "796A2A1915246475",                              // c
    "7D74 784A3A1915344476",                         // d
    "1777796A2A1915246475",                          // e
    "6C5D4D3C34 1A5A",                               // f
    "7A72612112 784A3A1915344476",                   // g
    "1D14 184A6A7974",                               // h
    "4D4C 2A4A44 2464",                              // i
    "5D5C 3A5A52412112",                             // j
    "1D14 6A17 3864",                                // k
    "2D4D44 2464",                                   // l
    "1A14 182A3A4944 495A6A7974",                    // m
    "1A14 184A6A7974",                               // n
    "2A6A7975642415192A",                            // o
    "1A11 184A5A7975544416",                         // p
    "7A71 784A3A1915344476",                         // q
    "1A14 184A6A79",                                 // r
    "796A2A1928687775642415",                        // s
    "3D35446475 1A6A",                               // t
    "1A15244476 7A74",                               // u
    "1A447A",                                        // v
    "1A2448647A",                                    // w
    "1A74 7A14",                                     // x
    "1A44 7A442111",                                 // y
    "1A7A1474",                                      // z
    "6E4D4938474362",                                // {
    "4E42",                                          // |
    "2E4D4958474322",                                // }
    "1729395778",                                    // ~
    "",                                              // No-break space
    "4B4A 4841",                                     // ¡
    "796A2A1915246475 4C42",                         // ¢
    "7C6D4D3C34 1474 1868",                          // £
    "2A6A66262A",                                    // ¤
    "1D487D 4844 2767 2565",                         // ¥
    "4E49 4742",                                     // ¦
    "6D5E3E2D2C6967 6866553524 2C2A2956",            // §
    "3D3C 5D5C",                                     // ¨
    "1C3E5E7C756323151C 5B5B3B3B37375757",           // ©
    "2B6B7A78 7A2A1918285879",                       // ª
    "4A1844 7A4874",                                 // «
    "187875",                                        // ¬
    "1878",                                          // Soft hyphen
    "1C3E5E7C756323151C 373B5B5B5A5939 4957",        // ®
    "1D7D",                                          // ¯
    "3D5D5B3B3D",                                    // °
    "4B46 1979 1474",                                // ±
    "1B1C2D6D7C7B1878",                              // ²
    "1C2D6D7C7B6A 3A6A7A78682818",                   // ³
    "5D3B",                                          // ´
    "1A11 15244476 7A74",                            // µ
    "7D3D1C1A2959 5D54 7D74",                        // ¶
    "4948",                                          // ·
    "444332",                                        // ¸
    "2B4D48 2868",                                   // ¹
    "2B6B7A786828181A2B",                            // º
    "1A4814 4A7844",                                 // »
    "0C1D19 0929 1678 8682 865383",                  // ¼
    "0C1D19 0929 1678 5556668686855282",             // ½
    "0D0D2D2D2C2B 1B2B2B29290909 1678 8682 865383",  // ¾
    "4A49 4746151424647576",                         // ¿
    "14174B7774 1777 3F5D",                          // À
    "14174B7774 1777 5F3D",                          // Á
    "14174B7774 1777 2D4F6D",                        // Â
    "14174B7774 1777 2D3E5D6E",                      // Ã
    "14174B7774 1777 3F3E 5F5E",                     // Ä
    "14174B7774 1777 3F5F5D3D3F",                    // Å
    "143D7D 4D4474 2969",                            // Æ
    "7C6D2D1C15246475 444332",                       // Ç
    "7B1B1474 1757 3F5D",                            // È
    "7B1B1474 1757 5F3D",                            // É
    "7B1B1474 1757 2D4F6D",                          // Ê
    "7B1B1474 1757 3F3E 5F5E",                       // Ë
    "2B6B 4B44 2464 3F5D",                           // Ì
    "2B6B 4B44 2464 5F3D",                           // Í
    "2B6B 4B44 2464 2D4F6D",                         // Î
    "2B6B 4B44 2464 3F3E 5F5E",                      // Ï
    "141D5D7B765414 0848",                           // Ð
    "141B747B 2D3E5D6E",                             // Ñ
    "2B6B7A746424141A2B 3F5D",                       // Ò
    "2B6B7A746424141A2B 5F3D",                       // Ó
    "2B6B7A746424141A2B 2D4F6D",                     // Ô
    "2B6B7A746424141A2B 2D3E5D6E",                   // Õ
    "2B6B7A746424141A2B 3F3E 5F5E",                  // Ö
    "1A76 167A",                                     // ×
    "2D6D7C756424151C2D 7D14",                       // Ø
    "1B142464747B 3F5D",                             // Ù
    "1B142464747B 5F3D",                             // Ú
    "1B142464747B 2D4F6D",                           // Û
    "1B142464747B 3F3E 5F5E",                        // Ü
    "1B477B 4744 5F3D",                              // Ý
    "1D14 1B6B7A786717",                             // Þ
    "141C2D4D5C5A397877756444",                      // ß
    "2A6A7974 78281715245476 3D5B",                  // à
    "2A6A7974 78281715245476 5D3B",                  // á
    "2A6A7974 78281715245476 2B4D6B",                // â
    "2A6A7974 78281715245476 2B3C5B6C",              // ã
    "2A6A7974 78281715245476 3D3C 5D5C",             // ä
    "2A6A7974 78281715245476 3D5D5B3B3D",            // å
    "1A3A4944  472715244475  495A6A797747",          // æ
    "796A2A1915246475 444332",                       // ç
    "1777796A2A1915246475 3D5B",                     // è
    "1777796A2A1915246475 5D3B",                     // é
    "1777796A2A1915246475 2B4D6B",                   // ê
    "1777796A2A1915246475 3D3C 5D5C",                // ë
    "2A4A44 2464 3D5B",                              // ì
    "2A4A44 2464 5D3B",                              // í
    "2A4A44 2464 2B4D6B",                            // î
    "2A4A44 2464 3D3C 5D5C",                         // ï
    "2A6A7975642415192A 793D 2B5D",                  // ð
    "1A14 184A6A7974 2B3C5B6C",                      // ñ
    "2A6A7975642415192A 3D5B",                       // ò
    "2A6A7975642415192A 5D3B",                       // ó
    "2A6A7975642415192A 2B4D6B",                     // ô
    "2A6A7975642415192A 2B3C5B6C",                   // õ
    "2A6A7975642415192A 3D3C 5D5C",                  // ö
    "1878 4B4A 4645",                                // ÷
    "2A6A7975642415192A 7A14",                       // ø
    "1A15244476 7A74 3D5B",                          // ù
    "1A15244476 7A74 5D3B",                          // ú
    "1A15244476 7A74 2B4D6B",                        // û
    "1A15244476 7A74 3D3C 5D5C",                     // ü
    "1A44 7A442111 5D3B",                            // ý
    "1D11 184A5A7975544416",                         // þ
    "1A44 7A442111 3D3C 5D5C",                       // ÿ
};

/// The shape of a character that the font does not have.
constexpr std::string_view kBox = "141D7D7414";

/// Return the value of a hexadecimal digit.
constexpr int digit(char character) { return character <= '9' ? character - '0' : character - 'A' + 10; }

/// Return the shape of a character.
std::string_view shape_of(char32_t character) {
  // The table has no control characters.
  constexpr char32_t kFirst = 0x20, kLastAscii = 0x7e, kFirstLatin = 0xa0, kLastLatin = 0xff;
  if (character >= kFirst && character <= kLastAscii) {
    return kShapes[character - kFirst];
  }
  if (character >= kFirstLatin && character <= kLastLatin) {
    return kShapes[character - kFirstLatin + kLastAscii - kFirst + 1];
  }
  return character < kFirst ? std::string_view() : kBox;
}

}  // namespace

std::vector<StrokeFont::Stroke> StrokeFont::strokes(char32_t character) {
  std::vector<Stroke> out;
  // Two digits are a point, and a space starts a new stroke.
  for (std::string_view rest = shape_of(character); rest.size() >= 2; rest.remove_prefix(2)) {
    if (out.empty() || rest[0] == ' ') {
      out.emplace_back();
      rest.remove_prefix(rest[0] == ' ' ? 1 : 0);
    }
    out.back().push_back({static_cast<double>(digit(rest[0])), static_cast<double>(digit(rest[1]))});
  }
  return out;
}

}  // namespace openpcomm
