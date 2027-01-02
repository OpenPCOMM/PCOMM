// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_settings.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

#include "openpcomm/keypad.h"

namespace openpcomm {

namespace {

// The names of the connection types. The public documents do not give the
// names of other programs, thus these are our own.
constexpr std::string_view kLinkNames[] = {"", "sna-ethernet", "sna-sdlc", "sna-ee", "sna-anynet"};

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
                                  {"SNAStation", &SnaSettings::station, 16, 0xfe},
                                  {"SNAPeer", &SnaSettings::peer, 10, 1}};

/// A key with a text.
struct TextKey {
  const char* name;
  std::string SnaSettings::*value;
};
constexpr TextKey kTexts[] = {{"SNAAdapter", &SnaSettings::adapter},
                              {"SNAHostAddress", &SnaSettings::host_address},
                              {"SNAOwnAddress", &SnaSettings::own_address},
                              {"SNAName", &SnaSettings::name},
                              {"SNAHostName", &SnaSettings::host_name},
                              {"SNAMode", &SnaSettings::mode}};

/// Return true if a text is a name of SNA: one to eight letters, digits,
/// and the characters @, # and $. The first one is not a digit.
bool is_name(std::string_view text) {
  constexpr std::string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ@#$", kDigits = "0123456789";
  constexpr std::size_t kLongest = 8;
  return !text.empty() && text.size() <= kLongest && kLetters.find(text[0]) != std::string_view::npos &&
         std::ranges::all_of(text, [&](char letter) {
           return kLetters.find(letter) != std::string_view::npos || kDigits.find(letter) != std::string_view::npos;
         });
}

}  // namespace

bool SnaSettings::is_complete_name(std::string_view text) {
  const std::size_t period = text.find('.');
  return period != std::string_view::npos && is_name(text.substr(0, period)) && is_name(text.substr(period + 1));
}

const char* SnaSettings::link_name() const { return kLinkNames[static_cast<int>(link)].data(); }

SnaSettings SnaSettings::read(const IniFile& file, const std::string& section, const std::string& link) {
  SnaSettings out;
  if (const auto found = std::ranges::find(kLinkNames, std::string_view(link)); found != std::end(kLinkNames)) {
    out.link = static_cast<SnaLinkType>(found - std::begin(kLinkNames));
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
