// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_settings.h"

#include <cstdio>

#include "openpcomm/keypad.h"

namespace openpcomm {

namespace {

// The names of the connection types. The public documents do not give the
// names of other programs, thus these are our own.
constexpr const char* kLinkNames[] = {"", "sna-ethernet", "sna-sdlc"};

/// A key with a number.
struct NumberKey {
  const char* name;
  int SnaSettings::*value;
  int base;
  int highest;
};
constexpr NumberKey kNumbers[] = {{"SNAUnit", &SnaSettings::unit, 10, 254},
                                  {"SNABlock", &SnaSettings::block, 16, 0xfff},
                                  {"SNANumber", &SnaSettings::number, 16, 0xfffff},
                                  {"SNAMaxData", &SnaSettings::maximum, 10, 4105},
                                  {"SNAHostSAP", &SnaSettings::host_service, 16, 0xfe},
                                  {"SNAStation", &SnaSettings::station, 16, 0xfe}};

/// A key with a text.
struct TextKey {
  const char* name;
  std::string SnaSettings::*value;
};
constexpr TextKey kTexts[] = {{"SNAAdapter", &SnaSettings::adapter},
                              {"SNAHostAddress", &SnaSettings::host_address},
                              {"SNAOwnAddress", &SnaSettings::own_address}};

}  // namespace

const char* SnaSettings::link_name() const { return kLinkNames[static_cast<int>(link)]; }

SnaSettings SnaSettings::read(const IniFile& file, const std::string& section, const std::string& link) {
  SnaSettings out;
  for (const SnaLinkType type : {SnaLinkType::Ethernet, SnaLinkType::Sdlc}) {
    if (link == kLinkNames[static_cast<int>(type)]) {
      out.link = type;
    }
  }
  for (const NumberKey& key : kNumbers) {
    const auto value = read_number(file.get(section, key.name, ""), key.base);
    if (value && *value >= 0 && *value <= key.highest) {
      out.*key.value = *value;
    }
  }
  for (const TextKey& key : kTexts) {
    out.*key.value = file.get(section, key.name, "");
  }
  return out;
}

void SnaSettings::write(IniFile& file, const std::string& section, const SnaSettings& old) const {
  for (const NumberKey& key : kNumbers) {
    if (this->*key.value != old.*key.value) {
      char text[16];
      std::snprintf(text, sizeof text, key.base == 16 ? "%X" : "%d", this->*key.value);
      file.set(section, key.name, text);
    }
  }
  for (const TextKey& key : kTexts) {
    if (this->*key.value != old.*key.value) {
      file.set(section, key.name, this->*key.value);
    }
  }
}

}  // namespace openpcomm
