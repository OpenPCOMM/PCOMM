// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/printer_device.h"

#include <algorithm>
#include <cctype>

namespace openpcomm {

namespace {

const std::string kSection = "5250";

constexpr PaperSource kSources[] = {
    {"*NONE", PrinterDevice::kNone, true, true}, {"*MFRTYPMDL", PrinterDevice::kOfModel, true, true},
    {"*LETTER", 0x01, true, false},  {"*LEGAL", 0x02, true, false},   {"*EXECUTIVE", 0x03, true, false},
    {"*A4", 0x04, true, false},      {"*A5", 0x05, true, false},      {"*B5", 0x06, true, true},
    {"*CONT80", 0x07, true, false},  {"*CONT132", 0x08, true, false}, {"*MONARCH", 0x09, false, true},
    {"*NUMBER9", 0x0a, false, true}, {"*NUMBER10", 0x0b, false, true}, {"*C5", 0x0c, false, true},
    {"*DL", 0x0d, false, true},      {"*A3", 0x0e, true, false},      {"*B4", 0x0f, true, false},
    {"*LEDGER", 0x10, true, false}};

/// The keys with a text.
constexpr std::pair<const char*, std::string PrinterDevice::*> kTexts[] = {
    {"MsgQueue", &PrinterDevice::message_queue},
    {"MsgLibrary", &PrinterDevice::message_library},
    {"ManufacturerModel", &PrinterDevice::model},
    {"WsObject", &PrinterDevice::custom_object},
    {"WsLibrary", &PrinterDevice::custom_library}};
/// The keys with Y or N.
constexpr std::pair<const char*, std::optional<bool> PrinterDevice::*> kFlags[] = {
    {"HostPrintTransform", &PrinterDevice::transform}, {"ASCII899", &PrinterDevice::ascii899}};
/// The keys with a paper.
constexpr std::pair<const char*, std::optional<std::uint8_t> PrinterDevice::*> kPapers[] = {
    {"PaperSource1", &PrinterDevice::paper_source1},
    {"PaperSource2", &PrinterDevice::paper_source2},
    {"EnvelopType", &PrinterDevice::envelope}};

/// Return the name of a paper in the file.
std::string name_of(std::optional<std::uint8_t> code) {
  const auto found = std::ranges::find(kSources, code.value_or(PrinterDevice::kOfModel), &PaperSource::code);
  return found == std::end(kSources) ? "*DEFAULT" : found->name;
}

}  // namespace

std::span<const PaperSource> PaperSource::all() { return kSources; }

PrinterDevice default_printer_device() {
  PrinterDevice out;
  out.message_queue = "QSYSOPR";
  out.message_library = "*LIBL";
  out.font = "11";  // Courier with 10 characters in one inch.
  out.model = "*HP4";
  out.transform = false;
  out.paper_source1 = PrinterDevice::kOfModel;
  out.paper_source2 = PrinterDevice::kNone;
  out.envelope = PrinterDevice::kNone;
  out.ascii899 = false;
  out.custom_object = out.custom_library = "*NONE";
  return out;
}

PrinterDevice read_printer_device(const IniFile& file) {
  PrinterDevice out = default_printer_device();
  for (const auto& [key, value] : kTexts) {
    out.*value = file.get(kSection, key, out.*value);
  }
  for (const auto& [key, value] : kFlags) {
    if (const std::string text = file.get(kSection, key, ""); !text.empty()) {
      out.*value = text[0] == 'Y' || text[0] == 'y';
    }
  }
  for (const auto& [key, value] : kPapers) {
    const auto text = file.get(kSection, key);
    const auto found = text ? std::ranges::find(kSources, *text, [](const PaperSource& item) { return std::string(item.name); })
                            : std::end(kSources);
    if (found != std::end(kSources)) {
      out.*value = found->code;
    }
  }
  // Other programs have the name of a font here. The host needs a number.
  const std::string font = file.get(kSection, "HostFont", out.font);
  if (std::ranges::all_of(font, [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; })) {
    out.font = font;
  }
  return out;
}

void write_printer_device(const PrinterDevice& device, IniFile& file) {
  const PrinterDevice old = read_printer_device(file);
  const auto set = [&file](const char* key, bool changed, const std::string& value) {
    if (changed) {
      file.set(kSection, key, value);
    }
  };
  for (const auto& [key, value] : kTexts) {
    set(key, device.*value != old.*value, device.*value);
  }
  for (const auto& [key, value] : kFlags) {
    set(key, device.*value != old.*value, device.*value == true ? "Y" : "N");
  }
  for (const auto& [key, value] : kPapers) {
    set(key, device.*value != old.*value, name_of(device.*value));
  }
  set("HostFont", device.font != old.font, device.font);
}

PrinterDevice used_printer_device(const PrinterDevice& device) {
  PrinterDevice out = device;
  if (device.transform != true) {
    out.model.clear();
    out.paper_source1 = out.paper_source2 = out.envelope = std::nullopt;
    out.ascii899 = std::nullopt;
    out.custom_object.clear();
    out.custom_library.clear();
  }
  return out;
}

}  // namespace openpcomm
