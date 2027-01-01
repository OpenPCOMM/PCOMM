// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/print_settings.h"

#include <algorithm>
#include <charconv>
#include <iterator>

namespace openpcomm {

namespace {

/// Return a size from tenths of a millimeter.
constexpr PaperSize metric(int width, int height) {
  return {(width * kInch + 127) / 254, (height * kInch + 127) / 254};
}

constexpr Paper kPapers[] = {{"Letter", {kInch * 17 / 2, kInch * 11}},
                             {"Legal", {kInch * 17 / 2, kInch * 14}},
                             {"Executive", {kInch * 29 / 4, kInch * 21 / 2}},
                             {"Ledger", {kInch * 11, kInch * 17}},
                             {"A3", metric(2970, 4200)},
                             {"A4", metric(2100, 2970)},
                             {"A5", metric(1480, 2100)},
                             {"B4", metric(2570, 3640)},
                             {"B5", metric(1820, 2570)},
                             {"Listing", {kInch * 119 / 8, kInch * 11}}};

constexpr const char* kTargets[] = {"Printer", "PDF", "Text"};

/// A setting that is a number. It has a key in the file and two limits.
template <typename Owner>
struct NumberKey {
  const char* key;
  int Owner::*value;
  int low, high;
};
/// A setting that is Y or N.
template <typename Owner>
struct FlagKey {
  const char* key;
  bool Owner::*value;
  bool inverse = false;  ///< Y is the value false.
};

constexpr NumberKey<PageSetup> kPageNumbers[] = {{"PrintMargin", &PageSetup::margin, 0, 3000},
                                                 {"PrintCPI", &PageSetup::characters_per_inch, 0, 40},
                                                 {"PrintLPI", &PageSetup::lines_per_inch, 0, 40},
                                                 {"PrintColumns", &PageSetup::columns, 0, 255},
                                                 {"PrintLines", &PageSetup::lines, 0, 255},
                                                 {"PrintScreens", &PageSetup::screens, 1, PageSetup::kMaxScreens}};
constexpr FlagKey<PageSetup> kPageFlags[] = {{"PrintLandscape", &PageSetup::landscape},
                                             {"PrintSkipEmpty", &PageSetup::skip_empty},
                                             {"PrintColor", &PageSetup::color}};
constexpr NumberKey<PrintSettings> kNumbers[] = {{"PrintPictureDivisor", &PrintSettings::divisor, 1, PrintSettings::kMaxDivisor}};
constexpr FlagKey<PrintSettings> kFlags[] = {{"PrintAppend", &PrintSettings::append},
                                             {"PrintAsk", &PrintSettings::ask},
                                             {"PrintPictureOnWhite", &PrintSettings::on_white}};

// The section and the keys are the ones of the files that users already have.
const std::string kHostSection = "printers";
constexpr NumberKey<HostPrintOptions> kHostNumbers[] = {{"MPP", &HostPrintOptions::columns, 1, 255},
                                                        {"MPL", &HostPrintOptions::lines, 1, 255},
                                                        {"TerminateTime", &HostPrintOptions::end_seconds, 0, 32767},
                                                        {"ConcatenateTime", &HostPrintOptions::join_seconds, 0, 32767}};
constexpr FlagKey<HostPrintOptions> kHostFlags[] = {{"PRTOPT1", &HostPrintOptions::skip_null_lines},
                                                    {"PRTOPT2", &HostPrintOptions::nulls_as_spaces},
                                                    {"PRTOPT4", &HostPrintOptions::new_line_at_end, true},
                                                    {"PRTOPT5", &HostPrintOptions::ignore_first_form_feed},
                                                    {"PRTOPT6", &HostPrintOptions::form_feed_uses_position},
                                                    {"FFAnyPos", &HostPrintOptions::form_feed_anywhere},
                                                    {"ATRN", &HostPrintOptions::ascii_transparent},
                                                    {"AutoOrient", &HostPrintOptions::auto_orient}};

/// Reads the keys of one section.
struct Reader {
  const IniFile& file;
  const std::string& section;

  std::string text(const char* key, const std::string& usual) const { return file.get(section, key, usual); }

  /// Read numbers. A value that is not in its limits has no function.
  template <typename Owner>
  void read(std::span<const NumberKey<Owner>> keys, Owner& out) const {
    for (const auto& item : keys) {
      const std::string value = text(item.key, "");
      int number = 0;
      const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
      if (result.ec == std::errc{} && number >= item.low && number <= item.high) {
        out.*item.value = number;
      }
    }
  }
  /// Read Y or N values.
  template <typename Owner>
  void read(std::span<const FlagKey<Owner>> keys, Owner& out) const {
    for (const auto& item : keys) {
      if (const std::string value = text(item.key, ""); !value.empty()) {
        out.*item.value = (value[0] == 'Y' || value[0] == 'y' || value[0] == '1') != item.inverse;
      }
    }
  }
};

/// Writes the keys that changed to one section.
struct Writer {
  IniFile& file;
  const std::string& section;

  void text(const char* key, const std::string& value, const std::string& old) const {
    if (value != old) {
      file.set(section, key, value);
    }
  }
  template <typename Owner>
  void write(std::span<const NumberKey<Owner>> keys, const Owner& now, const Owner& old) const {
    for (const auto& item : keys) {
      text(item.key, std::to_string(now.*item.value), std::to_string(old.*item.value));
    }
  }
  template <typename Owner>
  void write(std::span<const FlagKey<Owner>> keys, const Owner& now, const Owner& old) const {
    for (const auto& item : keys) {
      text(item.key, now.*item.value != item.inverse ? "Y" : "N", old.*item.value != item.inverse ? "Y" : "N");
    }
  }
};

}  // namespace

std::span<const Paper> Paper::all() { return kPapers; }

PaperSize Paper::find(const std::string& name) {
  const auto found = std::ranges::find(kPapers, name, [](const Paper& paper) { return std::string(paper.name); });
  return found == std::end(kPapers) ? PaperSize{} : found->size;
}

std::string Paper::name_of(PaperSize size) {
  const auto found = std::ranges::find(kPapers, size, &Paper::size);
  return found == std::end(kPapers) ? "" : found->name;
}

PrintSettings PrintSettings::read(const IniFile& file, const std::string& section) {
  const Reader in{file, section};
  PrintSettings out;
  const auto target = std::ranges::find(kTargets, in.text("PrintTo", ""));
  if (target != std::end(kTargets)) {
    out.target = static_cast<Target>(target - std::begin(kTargets));
  }
  out.printer = in.text("Printer", "");
  out.file = in.text("PrintFile", "");
  out.definition = in.text("PrintDefinition", "");
  out.page.font = in.text("PrintFont", out.page.font);
  out.page.paper = Paper::find(in.text("PrintPaper", ""));
  in.read<PageSetup>(kPageNumbers, out.page);
  in.read<PageSetup>(kPageFlags, out.page);
  in.read<PrintSettings>(kNumbers, out);
  in.read<PrintSettings>(kFlags, out);
  return out;
}

void PrintSettings::write(IniFile& file, const std::string& section) const {
  const PrintSettings old = read(file, section);
  const Writer out{file, section};
  out.text("PrintTo", kTargets[static_cast<int>(target)], kTargets[static_cast<int>(old.target)]);
  out.text("Printer", printer, old.printer);
  out.text("PrintFile", this->file, old.file);
  out.text("PrintDefinition", definition, old.definition);
  out.text("PrintFont", page.font, old.page.font);
  out.text("PrintPaper", Paper::name_of(page.paper), Paper::name_of(old.page.paper));
  out.write<PageSetup>(kPageNumbers, page, old.page);
  out.write<PageSetup>(kPageFlags, page, old.page);
  out.write<PrintSettings>(kNumbers, *this, old);
  out.write<PrintSettings>(kFlags, *this, old);
}

HostPrintOptions read_host_print(const IniFile& file) {
  const Reader in{file, kHostSection};
  HostPrintOptions out;
  in.read<HostPrintOptions>(kHostNumbers, out);
  in.read<HostPrintOptions>(kHostFlags, out);
  return out;
}

void write_host_print(const HostPrintOptions& options, IniFile& file) {
  const HostPrintOptions old = read_host_print(file);
  const Writer out{file, kHostSection};
  out.write<HostPrintOptions>(kHostNumbers, options, old);
  out.write<HostPrintOptions>(kHostFlags, options, old);
}

}  // namespace openpcomm
