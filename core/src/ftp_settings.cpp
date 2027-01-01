// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/ftp_settings.h"

#include "ini_keys.h"

namespace openpcomm {

namespace {

const std::string kSection = "OpenPCOMM.FTP";
constexpr const char* kSecurity[] = {"None", "Explicit", "Implicit"};
constexpr NumberKey<FtpSettings> kNumbers[] = {{"Port", &FtpSettings::port, 1, 65535}};

/// The settings that are text.
struct TextKey {
  const char* key;
  std::string FtpSettings::*value;
};
constexpr TextKey kTexts[] = {{"Host", &FtpSettings::host},
                              {"User", &FtpSettings::user},
                              {"Trust", &FtpSettings::trusted_certificate},
                              {"Folder", &FtpSettings::folder}};

}  // namespace

FtpSettings FtpSettings::read(const IniFile& file) {
  const Reader in{file, kSection};
  FtpSettings out;
  for (const TextKey& item : kTexts) {
    out.*item.value = in.text(item.key, "");
  }
  out.security = in.name("Security", kSecurity, out.security);
  out.port = usual_port(out.security);
  in.read<FtpSettings>(kNumbers, out);
  return out;
}

void FtpSettings::write(IniFile& file) const {
  const FtpSettings old = read(file);
  const Writer out{file, kSection};
  for (const TextKey& item : kTexts) {
    out.text(item.key, this->*item.value, old.*item.value);
  }
  out.name("Security", kSecurity, security, old.security);
  out.write<FtpSettings>(kNumbers, *this, old);
}

}  // namespace openpcomm
