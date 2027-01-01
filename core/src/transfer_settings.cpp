// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/transfer_settings.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <sstream>
#include <string_view>

#include "ini_keys.h"

namespace openpcomm {

namespace {

const std::string kSection = "OpenPCOMM.Transfer";
const std::string kListSection = "Transfer List";

using Options = IndFileOptions;
constexpr const char* kHosts[] = {"TSO", "CMS", "CICS"};
constexpr const char* kClears[] = {"Usual", "Always", "Never"};
constexpr const char* kFormats[] = {"", "F", "V", "U"};
constexpr const char* kSpaces[] = {"", "Tracks", "Cylinders", "Blocks"};
constexpr NumberKey<Options> kTypeNumbers[] = {{"record", &Options::record_length, 0, 32767},
                                               {"block", &Options::block_size, 0, 32767},
                                               {"primary", &Options::primary, 0, 9999999},
                                               {"secondary", &Options::secondary, 0, 9999999},
                                               {"average", &Options::average_block, 0, 65535}};
constexpr FlagKey<Options> kTypeFlags[] = {{"text", &Options::text}, {"lines", &Options::lines}, {"append", &Options::append}};
constexpr const char* kProtocols[] = {"XMODEM", "XMODEM-1K", "YMODEM", "YMODEM-G", "ZMODEM", "Kermit"};
constexpr FlagKey<ModemSettings> kModemFlags[] = {{"StartHost", &ModemSettings::start_host},
                                                  {"Resume", &ModemSettings::resume},
                                                  {"AskForZmodem", &ModemSettings::ask}};
constexpr NumberKey<TransferSettings> kNumbers[] = {
    {"PacketSize", &TransferSettings::packet_size, IndFileTransfer::kSmallestPacket, IndFileTransfer::kLargestPacket},
    {"Timeout", &TransferSettings::timeout, 0, 65535},
    {"Pause", &TransferSettings::pause, 0, 60000},
    {"LocalCodePage", &TransferSettings::local_page, 1, 65535}};

/// Divide a text at a character.
std::vector<std::string> split(const std::string& text, char separator) {
  std::istringstream in(text);
  std::vector<std::string> out;
  for (std::string part; std::getline(in, part, separator);) {
    out.push_back(part);
  }
  return out;
}

char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 0x20) : c; }
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; }
std::string lower(std::string text) {
  std::ranges::transform(text, text.begin(), [](char c) { return lower(c); });
  return text;
}
std::string upper(std::string text) {
  std::ranges::transform(text, text.begin(), [](char c) { return upper(c); });
  return text;
}

/// Compare a name with a pattern. The case of the letters has no function.
/// @param stars  Gets the text for each * of the pattern.
bool matches(std::string_view pattern, std::string_view name, std::vector<std::string>& stars) {
  for (; !pattern.empty() && pattern[0] != '*'; pattern.remove_prefix(1), name.remove_prefix(1)) {
    if (name.empty() || lower(pattern[0]) != lower(name[0])) {
      return false;
    }
  }
  if (pattern.empty()) {
    return name.empty();
  }
  // A longer text for this * has priority, thus "a.b.txt" keeps "a.b".
  for (std::size_t length = name.size() + 1; length-- > 0;) {
    stars.emplace_back(name.substr(0, length));
    if (matches(pattern.substr(1), name.substr(length), stars)) {
      return true;
    }
    stars.pop_back();
  }
  return false;
}

/// Put the text for each * into a second pattern. If it has fewer of them,
/// the last ones have priority.
std::string fill(const std::string& pattern, const std::vector<std::string>& stars) {
  const auto count = static_cast<std::size_t>(std::ranges::count(pattern, '*'));
  std::size_t next = stars.size() - std::min(stars.size(), count);
  std::string out;
  for (const char c : pattern) {
    if (c != '*') {
      out += c;
    } else if (next < stars.size()) {
      out += stars[next++];
    }
  }
  return out;
}

/// Return the name of a file without its folder.
std::string file_name(const std::string& path) { return path.substr(path.find_last_of("/\\:") + 1); }

/// Return a part of a host name with only the characters that a host
/// accepts.
std::string host_part(const std::string& text) {
  constexpr std::size_t kMax = 8;
  std::string out;
  for (const char c : text) {
    const char letter = upper(c);
    const bool digit = letter >= '0' && letter <= '9';
    if (digit && out.empty()) {
      out += '#';  // The first character cannot be a digit.
    }
    if (digit || (letter >= 'A' && letter <= 'Z') || letter == '#' || letter == '@' || letter == '$') {
      out += letter;
    }
  }
  return out.substr(0, kMax);
}

/// Make the usual name of a host file from the name of a local file.
std::string usual_host_name(const TransferSettings& settings, const std::string& local) {
  std::vector<std::string> parts;
  for (const std::string& part : split(file_name(local), '.')) {
    if (std::string text = host_part(part); !text.empty()) {
      parts.push_back(std::move(text));
    }
  }
  if (parts.empty()) {
    parts.emplace_back("FILE");
  }
  const std::string& place = settings.place;
  switch (settings.host) {
    case Options::Host::Cms:
      return parts[0] + " " + (parts.size() > 1 ? parts.back() : "FILE") + " " + (place.empty() ? "A" : place);
    case Options::Host::Cics: return parts[0];
    case Options::Host::Tso: break;
  }
  if (!place.empty()) {
    const bool quoted = place.ends_with('\'');
    return place.substr(0, place.size() - quoted) + "(" + parts[0] + ")" + (quoted ? "'" : "");
  }
  std::string out;
  for (const std::string& part : parts) {
    out += (out.empty() ? "" : ".") + part;
  }
  return out;
}

/// Make the usual name of a local file from the name of a host file.
std::string usual_local_name(const TransferSettings& settings, std::string host) {
  std::erase(host, '\'');
  if (settings.host == Options::Host::Cms) {
    const auto parts = split(host, ' ');
    return lower(parts.size() > 1 ? parts[0] + "." + parts[1] : host);
  }
  // A member has its name, and the last part of the name of the data set.
  const std::size_t open = host.find('(');
  const std::string set = host.substr(0, open);
  const std::size_t dot = set.rfind('.');
  if (open != std::string::npos) {
    const std::string member = host.substr(open + 1, host.find(')') - open - 1);
    return lower(member + "." + (dot == std::string::npos ? set : set.substr(dot + 1)));
  }
  const std::size_t before = dot == std::string::npos || dot == 0 ? std::string::npos : set.rfind('.', dot - 1);
  return lower(before == std::string::npos ? set : set.substr(before + 1));
}

/// Return true if files with this name usually have text.
bool is_text(const std::string& name) {
  static constexpr const char* kExtensions[] = {"txt",  "text", "csv", "log", "lst",  "listing", "ini", "c",    "h",     "cpp",
                                                "cbl",  "cob",  "cpy", "jcl", "cntl", "asm",     "pli", "rexx", "exec",  "clist",
                                                "sql",  "xml",  "htm", "html", "json", "md",     "src", "data", "source", "cobol"};
  const std::string extension = lower(name.substr(name.rfind('.') + 1));
  return std::ranges::any_of(kExtensions, [&](const char* text) { return extension == text; });
}

/// Read a numbered list of lines, such as Type1 and Type2.
/// @param parse  The function that reads a line.
template <typename Item>
std::vector<Item> read_lines(const IniFile& file, const std::string& section, const std::string& key,
                             std::optional<Item> (*parse)(const std::string&)) {
  std::vector<Item> out;
  for (int number = 1;; ++number) {
    const auto line = file.get(section, key + std::to_string(number));
    if (!line) {
      return out;
    }
    if (auto item = parse(*line)) {
      out.push_back(std::move(*item));
    }
  }
}

/// Write a numbered list of lines.
template <typename Item>
void write_lines(IniFile& file, const std::string& section, const std::string& key, const std::vector<Item>& items) {
  std::size_t number = 1;
  for (const Item& item : items) {
    file.set(section, key + std::to_string(number++), item.line());
  }
  for (; file.get(section, key + std::to_string(number)); ++number) {
    file.remove(section, key + std::to_string(number));
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// TransferType and TransferItem

std::vector<TransferType> TransferType::usual() {
  return {{"Text", {}}, {"Binary", {.text = false, .lines = false}}, {"Append", {.append = true}}};
}

// A line is the name and the options that are not the usual ones, for
// example "Listing;format=F;record=133;other=...". The last part can have
// each character.

std::optional<TransferType> TransferType::parse(const std::string& line) {
  constexpr std::string_view kOther = ";other=";
  const std::size_t other = line.find(kOther);
  const auto parts = split(line.substr(0, other), ';');
  if (parts.empty() || parts[0].empty()) {
    return std::nullopt;
  }
  IniFile keys;
  const std::string section = "type";
  for (std::size_t i = 1; i < parts.size(); ++i) {
    const std::size_t equal = parts[i].find('=');
    if (equal != std::string::npos) {
      keys.set(section, parts[i].substr(0, equal), parts[i].substr(equal + 1));
    }
  }
  TransferType out{parts[0]};
  const Reader in{keys, section};
  in.read<Options>(kTypeFlags, out.options);
  in.read<Options>(kTypeNumbers, out.options);
  out.options.format = in.name("format", kFormats, out.options.format);
  out.options.space = in.name("space", kSpaces, out.options.space);
  if (other != std::string::npos) {
    out.options.other = line.substr(other + kOther.size());
  }
  return out;
}

std::string TransferType::line() const {
  IniFile keys;
  const std::string section = "type";
  const Writer out{keys, section};
  const Options usual;
  out.write<Options>(kTypeFlags, options, usual);
  out.name("format", kFormats, options.format, usual.format);
  out.write<Options>(kTypeNumbers, options, usual);
  out.name("space", kSpaces, options.space, usual.space);
  std::string line = name;
  for (const auto& [key, value] : keys.entries(section)) {
    line += ";" + key + "=" + value;
  }
  return line + (options.other.empty() ? "" : ";other=" + options.other);
}

std::optional<TransferItem> TransferItem::parse(const std::string& line) {
  const auto parts = split(line, '|');
  if (parts.size() != 3) {
    return std::nullopt;
  }
  return TransferItem{parts[0], parts[1], parts[2]};
}

// No file name of Windows or of a host has the character |.
std::string TransferItem::line() const { return local + "|" + host + "|" + type; }

// ---------------------------------------------------------------------------
// The changes of a translation table

std::string to_text(const TranslationChanges& changes) {
  std::string out;
  for (const auto& [character, code] : changes) {
    char text[16];
    std::snprintf(text, sizeof text, "%s%04X:%02X", out.empty() ? "" : " ", static_cast<unsigned>(character), code);
    out += text;
  }
  return out;
}

std::optional<TranslationChanges> parse_changes(const std::string& text) {
  TranslationChanges out;
  std::istringstream in(text);
  for (std::string word; in >> word;) {
    unsigned character = 0, code = 0;
    const char* const end = word.data() + word.size();
    const auto first = std::from_chars(word.data(), end, character, 16);
    if (first.ec != std::errc{} || first.ptr == end || *first.ptr != ':') {
      return std::nullopt;
    }
    const auto second = std::from_chars(first.ptr + 1, end, code, 16);
    if (second.ec != std::errc{} || second.ptr != end || character > 0x10ffff || code > 0xff) {
      return std::nullopt;
    }
    out.emplace_back(character, static_cast<std::uint8_t>(code));
  }
  return out;
}

// ---------------------------------------------------------------------------
// TransferSettings

TransferSettings TransferSettings::read(const IniFile& file) {
  const Reader in{file, kSection};
  TransferSettings out;
  out.host = in.name("Host", kHosts, out.host);
  out.program = in.text("Program", out.program);
  out.place = in.text("Place", "");
  out.folder = in.text("Folder", "");
  out.clear = in.name("Clear", kClears, out.clear);
  in.read<TransferSettings>(kNumbers, out);
  if (PcCodePage::find(out.local_page) == nullptr) {
    out.local_page = PcCodePage::kUtf8;
  }
  out.changes = parse_changes(in.text("Translation", "")).value_or(TranslationChanges{});
  if (auto types = read_lines(file, kSection, "Type", TransferType::parse); !types.empty()) {
    out.types = std::move(types);
  }
  out.modem.protocol = in.name("Protocol", kProtocols, out.modem.protocol);
  in.read<ModemSettings>(kModemFlags, out.modem);
  out.templates = read_lines(file, kSection, "Template", TransferTemplate::parse);
  return out;
}

void TransferSettings::write(IniFile& file) const {
  const TransferSettings old = read(file);
  const Writer out{file, kSection};
  out.name("Host", kHosts, host, old.host);
  out.text("Program", program, old.program);
  out.text("Place", place, old.place);
  out.text("Folder", folder, old.folder);
  out.name("Clear", kClears, clear, old.clear);
  out.write<TransferSettings>(kNumbers, *this, old);
  out.text("Translation", to_text(changes), to_text(old.changes));
  out.name("Protocol", kProtocols, modem.protocol, old.modem.protocol);
  out.write<ModemSettings>(kModemFlags, modem, old.modem);
  if (types != old.types) {
    write_lines(file, kSection, "Type", types);
  }
  if (templates != old.templates) {
    write_lines(file, kSection, "Template", templates);
  }
}

const TransferType* TransferSettings::find_type(const std::string& name) const {
  const auto found = std::ranges::find(types, name, &TransferType::name);
  return found == types.end() ? nullptr : &*found;
}

TransferItem TransferSettings::complete(bool send, const std::string& name) const {
  const std::string first = send ? file_name(name) : name;
  for (const TransferTemplate& rule : templates) {
    std::vector<std::string> stars;
    if (matches(send ? rule.local : rule.host, first, stars)) {
      for (std::string& star : stars) {
        star = send ? upper(star) : lower(star);
      }
      const std::string second = fill(send ? rule.host : rule.local, stars);
      return send ? TransferItem{name, second, rule.type} : TransferItem{second, name, rule.type};
    }
  }
  TransferItem out = send ? TransferItem{name, usual_host_name(*this, name), {}}
                          : TransferItem{usual_local_name(*this, name), name, {}};
  const auto usual = std::ranges::find(types, !is_text(file_name(out.local)),
                                       [](const TransferType& type) { return !type.options.text; });
  out.type = usual != types.end() ? usual->name : types.empty() ? "" : types[0].name;
  return out;
}

std::optional<IndFileTransfer::Options> TransferSettings::options(bool send, const TransferItem& item, int host_page) const {
  const TransferType* const type = find_type(item.type);
  const CodePage* const page = CodePage::find(host_page);
  if (type == nullptr || page == nullptr) {
    return std::nullopt;
  }
  IndFileTransfer::Options out;
  out.send = send;
  out.program = program;
  out.host_name = item.host;
  out.clear = clear == Clear::Always || (clear == Clear::Usual && host != Options::Host::Tso);
  out.file = type->options;
  out.file.host = host;
  out.text.host = page;
  out.text.local = PcCodePage::find(local_page);
  out.text.lines = type->options.lines;
  out.text.changes = changes;
  out.timeout = std::chrono::seconds(timeout);
  out.packet_size = packet_size;
  return out;
}

// ---------------------------------------------------------------------------
// TransferList

TransferList TransferList::read(const IniFile& file) { return {read_lines(file, kListSection, "File", TransferItem::parse)}; }

IniFile TransferList::to_file() const {
  IniFile out;
  write_lines(out, kListSection, "File", items);
  return out;
}

}  // namespace openpcomm
