// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/pdf_output.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include <vector>

#include "openpcomm/box_lines.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

/// Return a number of 1/1440 inch as points, which are 1/72 inch.
std::string points(int length) {
  char out[24];
  // The division is exact with 2 digits.
  std::snprintf(out, sizeof out, "%s%d.%02d", length < 0 ? "-" : "", std::abs(length) / 20, std::abs(length) % 20 * 5);
  return out;
}

/// Return a number as hexadecimal digits.
std::string hexadecimal(unsigned value, int digits) {
  char out[16];
  std::snprintf(out, sizeof out, "%0*X", digits, value);
  return out;
}

/// Return the UTF-16 units of a character as hexadecimal digits.
std::string utf16(char32_t c) {
  if (c < 0x10000) {
    return hexadecimal(c, 4);
  }
  return hexadecimal(0xd7c0 + (c >> 10), 4) + hexadecimal(0xdc00 | (c & 0x3ff), 4);
}

/// The objects of a PDF file.
class PdfFile {
 public:
  /// Get a number for an object that comes later.
  int reserve() {
    objects_.emplace_back();
    return static_cast<int>(objects_.size());
  }
  /// Write the content of an object.
  /// @param number  The number from reserve().
  void set(int number, std::string content) { objects_[static_cast<std::size_t>(number - 1)] = std::move(content); }
  /// Add an object.
  /// @return Its number.
  int add(std::string content) {
    objects_.push_back(std::move(content));
    return static_cast<int>(objects_.size());
  }
  /// Add an object with data.
  /// @param data     The data.
  /// @param entries  More entries for its dictionary.
  int add_stream(const std::string& data, const std::string& entries = {}) {
    return add("<</Length " + std::to_string(data.size()) + entries + ">>stream\n" + data + "\nendstream");
  }

  /// Return the file.
  /// @param root  The number of the catalog.
  /// @param info  The number of the information.
  std::string write(int root, int info) const {
    // The bytes in the second line show that the file is not only text.
    std::string out = "%PDF-1.4\n%\xe2\xe3\xcf\xd3\n";
    std::string places = "0000000000 65535 f \n";
    for (std::size_t i = 0; i < objects_.size(); ++i) {
      char place[32];
      std::snprintf(place, sizeof place, "%010u 00000 n \n", static_cast<unsigned>(out.size()));
      places += place;
      out += std::to_string(i + 1) + " 0 obj\n" + objects_[i] + "\nendobj\n";
    }
    const std::string size = std::to_string(objects_.size() + 1);
    const std::string start = std::to_string(out.size());
    return out + "xref\n0 " + size + "\n" + places + "trailer\n<</Size " + size + "/Root " + reference(root) + "/Info " +
           reference(info) + ">>\nstartxref\n" + start + "\n%%EOF\n";
  }

  /// Return the text that refers to an object.
  static std::string reference(int number) { return std::to_string(number) + " 0 R"; }

 private:
  std::vector<std::string> objects_;
};

/// The base class of the fonts in a PDF file.
class PdfFont {
 public:
  virtual ~PdfFont() = default;
  /// Return the operators that select the font.
  /// @param style  The style of the text.
  /// @param size   The size of the font, in points.
  virtual std::string select(const PrintStyle& style, const std::string& size) const = 0;
  /// Return a character as a text of the PDF language, and use it.
  virtual std::string encode(char32_t c) = 0;
  /// Return the width of a character, in 1/1000 of the size.
  virtual int width(char32_t c) const = 0;
  /// Return true if the font has a character.
  virtual bool has(char32_t c) const = 0;
  /// Write the font.
  /// @return The entries for the dictionary of the fonts.
  virtual std::string write(PdfFile& file) const = 0;
};

/// Return the operators for bold text with a font that has only one weight. A
/// line around the characters makes them bold.
std::string outline(const PrintStyle& style) { return style.bold ? "2 Tr .4 w " : "0 Tr "; }

/// The font Courier of the reader.
class CourierFont : public PdfFont {
 public:
  std::string select(const PrintStyle& style, const std::string& size) const override {
    // The other font of a page can change the kind of the text.
    return std::string(style.bold ? "/B " : "/R ") + size + " Tf 0 Tr ";
  }
  std::string encode(char32_t c) override { return hexadecimal(to_1252(c), 2); }
  int width(char32_t) const override { return 600; }
  bool has(char32_t c) const override { return to_1252(c) != '?' || c == U'?'; }
  std::string write(PdfFile& file) const override {
    const auto add = [&file](const std::string& name) {
      return PdfFile::reference(
          file.add("<</Type/Font/Subtype/Type1/BaseFont/" + name + "/Encoding/WinAnsiEncoding>>"));
    };
    const std::string regular = add("Courier"), bold = add("Courier-Bold");
    return "/R " + regular + "/B " + bold;
  }

 private:
  /// Return the byte of a character in Windows code page 1252.
  static unsigned to_1252(char32_t c) {
    constexpr char32_t kSpecial[32] = {0x20ac, 0,      0x201a, 0x192,  0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160,
                                       0x2039, 0x152,  0,      0x17d,  0,      0,      0x2018, 0x2019, 0x201c, 0x201d, 0x2022,
                                       0x2013, 0x2014, 0x2dc,  0x2122, 0x161,  0x203a, 0x153,  0,      0x17e, 0x178};
    if ((c >= 0x20 && c < 0x7f) || (c >= 0xa0 && c < 0x100)) {
      return c;
    }
    const auto found = c == 0 ? std::end(kSpecial) : std::ranges::find(kSpecial, c);
    return found == std::end(kSpecial) ? '?' : 0x80 + static_cast<unsigned>(found - std::begin(kSpecial));
  }
};

/// A font in the file. It has only the characters of the document.
class EmbeddedFont : public PdfFont {
 public:
  /// @param font  The font. It must exist longer than this object.
  explicit EmbeddedFont(const TrueTypeFont& font) : font_(font) {}

  std::string select(const PrintStyle& style, const std::string& size) const override {
    return "/R " + size + " Tf " + outline(style);
  }
  std::string encode(char32_t c) override {
    const int glyph = font_.glyph(c);
    used_.emplace(glyph, c);
    return hexadecimal(static_cast<unsigned>(glyph), 4);
  }
  int width(char32_t c) const override { return font_.width(font_.glyph(c)); }
  bool has(char32_t c) const override { return font_.glyph(c) != 0; }

  std::string write(PdfFile& file) const override {
    std::set<int> glyphs;
    std::string widths, characters;
    for (const auto& [glyph, c] : used_) {
      glyphs.insert(glyph);
      widths += std::to_string(glyph) + "[" + std::to_string(font_.width(glyph)) + "]";
      characters += "1 beginbfchar<" + hexadecimal(static_cast<unsigned>(glyph), 4) + "><" + utf16(c) + ">endbfchar\n";
    }
    const Bytes data = font_.subset(glyphs);
    const int program = file.add_stream(std::string(data.begin(), data.end()), "/Length1 " + std::to_string(data.size()));
    // The name has the mark of a font with a part of the characters.
    const std::string name = "/OPCOMM+Session";
    const auto box = font_.box();
    std::string numbers;
    for (const int side : box) {
      numbers += std::to_string(side) + " ";
    }
    const int descriptor = file.add("<</Type/FontDescriptor/FontName" + name + "/Flags 5/FontBBox[" + numbers +
                                    "]/ItalicAngle 0/Ascent " + std::to_string(font_.ascent()) + "/Descent " +
                                    std::to_string(font_.descent()) + "/CapHeight " + std::to_string(font_.ascent()) +
                                    "/StemV 80/FontFile2 " + PdfFile::reference(program) + ">>");
    const int font = file.add("<</Type/Font/Subtype/CIDFontType2/BaseFont" + name +
                              "/CIDSystemInfo<</Registry(Adobe)/Ordering(Identity)/Supplement 0>>/CIDToGIDMap/Identity/FontDescriptor " +
                              PdfFile::reference(descriptor) + "/W[" + widths + "]>>");
    const int map = file.add_stream(
        "/CIDInit /ProcSet findresource begin 12 dict begin begincmap\n"
        "/CIDSystemInfo<</Registry(Adobe)/Ordering(UCS)/Supplement 0>>def\n"
        "/CMapName/Adobe-Identity-UCS def /CMapType 2 def\n"
        "1 begincodespacerange<0000><FFFF>endcodespacerange\n" +
        characters + "endcmap CMapName currentdict /CMap defineresource pop end end\n");
    const int all = file.add("<</Type/Font/Subtype/Type0/BaseFont" + name +
                             "/Encoding/Identity-H/DescendantFonts[" + PdfFile::reference(font) + "]/ToUnicode " +
                             PdfFile::reference(map) + ">>");
    return "/R " + PdfFile::reference(all);
  }

 private:
  const TrueTypeFont& font_;
  std::map<int, char32_t> used_;  ///< The glyphs of the document.
};

/// A font of the reader for Chinese, Japanese and Korean characters. The file
/// has only the codes of the characters.
class AsianFont : public PdfFont {
 public:
  /// @param code_page  The host code page, which selects the language.
  explicit AsianFont(int code_page) : language_(find_language(code_page)) {}

  std::string select(const PrintStyle& style, const std::string& size) const override {
    return "/A " + size + " Tf " + outline(style);
  }
  std::string encode(char32_t c) override {
    used_ = true;
    return utf16(c);
  }
  int width(char32_t c) const override { return is_half(c) ? 500 : 1000; }
  bool has(char32_t c) const override {
    return is_half(c) || (c >= 0x2e80 && c < 0xa4d0) || (c >= 0xac00 && c < 0xd7a4) || (c >= 0xf900 && c < 0xfb00) ||
           (c >= 0xff00 && c < 0xfff0) || (c >= 0x20000 && c < 0x40000);
  }

  std::string write(PdfFile& file) const override {
    if (!used_) {
      return {};
    }
    const std::string name = std::string("/") + language_.font;
    const int descriptor = file.add("<</Type/FontDescriptor/FontName" + name +
                                    "/Flags 4/FontBBox[0 -120 1000 880]/ItalicAngle 0/Ascent 880/Descent -120/CapHeight 700/StemV 80>>");
    const int font = file.add("<</Type/Font/Subtype/CIDFontType0/BaseFont" + name + "/CIDSystemInfo<</Registry(Adobe)/Ordering(" +
                              language_.ordering + ")/Supplement 2>>/FontDescriptor " + PdfFile::reference(descriptor) +
                              "/DW 1000" + language_.widths + ">>");
    return "/A " + PdfFile::reference(file.add("<</Type/Font/Subtype/Type0/BaseFont" + name + "-" + language_.encoding + "/Encoding/" +
                                               language_.encoding + "/DescendantFonts[" + PdfFile::reference(font) + "]>>"));
  }

 private:
  /// The names that a PDF reader knows for one language.
  struct Language {
    const char *font, *ordering, *encoding, *widths;
  };
  /// Return true for a Katakana character with the width of a letter.
  static bool is_half(char32_t c) { return c >= 0xff61 && c <= 0xff9f; }
  static Language find_language(int code_page) {
    switch (code_page) {
      case 933: case 1364: return {"HYSMyeongJo-Medium", "Korea1", "UniKS-UTF16-H", ""};
      case 935: case 1388: return {"STSong-Light", "GB1", "UniGB-UTF16-H", ""};
      case 937: return {"MSung-Light", "CNS1", "UniCNS-UTF16-H", ""};
      // The characters 231 to 632 of this collection have half the width.
      default: return {"HeiseiKakuGo-W5", "Japan1", "UniJIS-UTF16-H", "/W[231 632 500]"};
    }
  }

  Language language_;
  bool used_ = false;
};

/// Return data in the form of the filter RunLengthDecode.
/// @param data  The data. Equal bytes side by side need less space.
std::string run_lengths(const std::string& data) {
  constexpr std::size_t kLongest = 128;
  std::string out;
  const auto equal_from = [&data](std::size_t at) {
    std::size_t end = at + 1;
    while (end < data.size() && end - at < kLongest && data[end] == data[at]) {
      ++end;
    }
    return end - at;
  };
  for (std::size_t at = 0; at < data.size();) {
    if (const std::size_t count = equal_from(at); count > 2) {
      out += static_cast<char>(257 - count);
      out += data[at];
      at += count;
      continue;
    }
    std::size_t end = at + 1;
    while (end < data.size() && end - at < kLongest && equal_from(end) <= 2) {
      ++end;
    }
    out += static_cast<char>(end - at - 1);
    out.append(data, at, end - at);
    at = end;
  }
  return out + '\x80';
}

/// Add the pixels of a picture to a file.
/// @return The number of the object.
int add_picture(PdfFile& file, const PrintPicture& picture) {
  std::set<std::uint32_t> colors;
  for (std::size_t i = 0; i < picture.pixels.size() && colors.size() <= 256; ++i) {
    colors.insert(picture.pixels[i]);
  }
  std::string space = "/DeviceRGB", data;
  if (colors.size() <= 256) {
    // One byte for each pixel is sufficient.
    std::map<std::uint32_t, char> numbers;
    std::string values;
    for (const std::uint32_t color : colors) {
      numbers.emplace(color, static_cast<char>(numbers.size()));
      values += hexadecimal(color, 6);
    }
    space = "[/Indexed/DeviceRGB " + std::to_string(numbers.size() - 1) + "<" + values + ">]";
    for (const std::uint32_t pixel : picture.pixels) {
      data += numbers[pixel];
    }
  } else {
    for (const std::uint32_t pixel : picture.pixels) {
      for (const int shift : {16, 8, 0}) {
        data += static_cast<char>(pixel >> shift);
      }
    }
  }
  return file.add_stream(run_lengths(data), "/Type/XObject/Subtype/Image/Width " + std::to_string(picture.columns) +
                                                "/Height " + std::to_string(picture.rows) + "/BitsPerComponent 8/ColorSpace" +
                                                space + "/Filter/RunLengthDecode");
}

/// Writes the operators of one page.
class PageContent {
 public:
  /// @param page      The page.
  /// @param font      The font of the file.
  /// @param asian     The font for the characters that the first one does not have.
  /// @param pictures  The number of pictures on the pages before this one.
  PageContent(const PrintPage& page, PdfFont& font, PdfFont& asian, std::size_t pictures)
      : page_(page), font_(font), asian_(asian) {
    for (const PrintPicture& picture : page.pictures) {
      out_ += "q " + points(picture.width) + " 0 0 " + points(picture.height) + " " + points(picture.x) + " " +
              points(page.paper.height - picture.y - picture.height) + " cm /P" + std::to_string(pictures++) + " Do Q\n";
    }
    for (const PrintRun& run : page.runs) {
      if (!run.text.empty()) {
        draw(run);
      }
    }
  }
  /// Return the operators.
  const std::string& text() const { return out_; }

 private:
  /// Select a color for all operators that follow.
  /// @param color  Red, green and blue as 0xRRGGBB.
  void use_color(std::uint32_t color) {
    if (color != color_) {
      color_ = color;
      std::string parts;
      for (const int shift : {16, 8, 0}) {
        char part[16];
        const unsigned thousandths = ((color >> shift) & 0xff) * 1000 / 255;
        std::snprintf(part, sizeof part, "%u.%03u ", thousandths / 1000, thousandths % 1000);
        parts += part;
      }
      out_ += parts + "rg " + parts + "RG\n";
    }
  }
  /// Fill a rectangle. The paper has its origin at the bottom.
  void fill(int x, int y, int width, int height) {
    out_ += points(x) + " " + points(page_.paper.height - y - height) + " " + points(width) + " " + points(height) + " re f\n";
  }

  /// Draw a character that the font does not draw well.
  /// @param character  The character.
  /// @param run        The characters with this one.
  /// @param x          The left side of the character.
  /// @return False if the font must draw it.
  bool draw_box(char32_t character, const PrintRun& run, int x) {
    if (character == U'\u2588') {
      fill(x, run.y, run.pitch, run.height);
      return true;
    }
    const int parts = line_parts(character);
    if (parts == kNoLine) {
      return false;
    }
    const int line = std::max(std::min(run.pitch, run.height) / 10, 5);
    const int middle = x + (run.pitch - line) / 2, center = run.y + (run.height - line) / 2;
    const int left = (parts & kLeft) != 0 ? x : middle, right = (parts & kRight) != 0 ? x + run.pitch : middle + line;
    const int top = (parts & kUp) != 0 ? run.y : center, bottom = (parts & kDown) != 0 ? run.y + run.height : center + line;
    fill(left, center, right - left, line);
    fill(middle, top, line, bottom - top);
    return true;
  }

  /// Draw the characters side by side.
  void draw(const PrintRun& run) {
    use_color(run.style.color);
    const int width = run.pitch * static_cast<int>(run.text.size());
    if (run.style.reverse) {
      fill(run.x, run.y, width, run.height);
      use_color(0xffffff);
    }
    if (run.style.underline) {
      fill(run.x, run.y + run.height - run.height / 12, width, std::max(run.height / 24, 5));
    }
    // The spaces at the ends have no function after the background.
    const int size = font_size(run), stretch = run.style.stretched ? 2 : 1;
    std::u32string text;
    std::size_t start = 0;
    PdfFont* font = &font_;
    const auto show = [&] {
      if (const std::size_t first = text.find_first_not_of(U' '); first != std::u32string::npos) {
        text = text.substr(first, text.find_last_not_of(U' ') + 1 - first);
        show_text(*font, text, run, run.x + static_cast<int>(start + first) * run.pitch, size, stretch);
      }
      text.clear();
    };
    for (std::size_t i = 0; i < run.text.size(); ++i) {
      if (draw_box(run.text[i], run, run.x + static_cast<int>(i) * run.pitch)) {
        show();
        start = i + 1;
      } else {
        PdfFont* const wanted = !font_.has(run.text[i]) && (run.wide || asian_.has(run.text[i])) ? &asian_ : &font_;
        if (wanted != font) {
          show();
          start = i;
          font = wanted;
        }
        text.push_back(run.text[i]);
      }
    }
    show();
  }

  /// Write the operators for text.
  /// @param font     The font.
  /// @param text     The characters.
  /// @param run      The source of the style and of the distances.
  /// @param x        The left side of the first character.
  /// @param size     The size of the font.
  /// @param stretch  1, or 2 for characters with a double width.
  void show_text(PdfFont& font, const std::u32string& text, const PrintRun& run, int x, int size, int stretch) {
    // The characters stand on a line one quarter of their size below the
    // middle of the place.
    const int y = page_.paper.height - run.y - run.height / 2 - size / 4;
    const int pitch = run.pitch / stretch;
    out_ += "BT " + font.select(run.style, points(size)) + std::to_string(100 * stretch) + " Tz 1 0 0 1 " + points(x) +
            " " + points(y) + " Tm [<";
    for (std::size_t i = 0; i < text.size(); ++i) {
      out_ += font.encode(text[i]);
      // Each character moves the place by its width. The number corrects it.
      const int correction = font.width(text[i]) - pitch * 1000 / size;
      if (i + 1 < text.size() && std::abs(correction) > 1) {
        out_ += ">" + std::to_string(correction) + "<";
      }
    }
    out_ += ">]TJ ET\n";
  }

  const PrintPage& page_;
  PdfFont& font_;
  PdfFont& asian_;
  std::string out_;
  std::uint32_t color_ = 0;
};

}  // namespace

std::string PdfOutput::write(const PrintDocument& document) const {
  PdfFile file;
  const int catalog = file.reserve(), pages = file.reserve(), resources = file.reserve();
  std::unique_ptr<PdfFont> font;
  if (font_) {
    font = std::make_unique<EmbeddedFont>(*font_);
  } else {
    font = std::make_unique<CourierFont>();
  }
  AsianFont asian(code_page_);
  std::string kids, pictures;
  std::size_t count = 0;
  for (const PrintPage& page : document.pages) {
    const int content = file.add_stream(PageContent(page, *font, asian, count).text());
    for (const PrintPicture& picture : page.pictures) {
      pictures += "/P" + std::to_string(count++) + " " + PdfFile::reference(add_picture(file, picture));
    }
    const int number = file.add("<</Type/Page/Parent " + PdfFile::reference(pages) + "/MediaBox[0 0 " +
                                points(page.paper.width) + " " + points(page.paper.height) + "]/Resources " +
                                PdfFile::reference(resources) + "/Contents " + PdfFile::reference(content) + ">>");
    kids += PdfFile::reference(number) + " ";
  }
  file.set(resources, "<</Font<<" + font->write(file) + asian.write(file) + ">>/XObject<<" + pictures + ">>>>");
  file.set(pages, "<</Type/Pages/Count " + std::to_string(document.pages.size()) + "/Kids[" + kids + "]>>");
  file.set(catalog, "<</Type/Catalog/Pages " + PdfFile::reference(pages) + ">>");
  std::string title;
  for (std::string_view rest = document.title; !rest.empty();) {
    title += utf16(take_utf8(rest));
  }
  return file.write(catalog, file.add("<</Title<FEFF" + title + ">/Producer(OpenPCOMM)>>"));
}

}  // namespace openpcomm
