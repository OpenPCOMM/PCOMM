// SPDX-License-Identifier: AGPL-3.0-only
#include "host_script.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "openpcomm/printer_device.h"
#include "openpcomm/utf8.h"
#include "test.h"

using namespace openpcomm;

namespace test {

namespace {

/// The names that a script can use for a byte.
const std::map<std::string, std::uint8_t> kNames = {
    {"IAC", 255},       {"DONT", 254},     {"DO", 253},         {"WONT", 252},      {"WILL", 251},
    {"SB", 250},        {"AO", 245},       {"IP", 244},         {"BREAK", 243},     {"NOP", 241},
    {"SE", 240},        {"EOR", 239},      {"BINARY", 0},       {"ECHO", 1},        {"SGA", 3},
    {"TIMING-MARK", 6}, {"TERMINAL-TYPE", 24}, {"END-OF-RECORD", 25}, {"NEW-ENVIRON", 39}, {"TN3270E", 40},
};

const std::map<std::string, Inhibit> kInhibits = {
    {"None", Inhibit::None}, {"Wait", Inhibit::Wait}, {"System", Inhibit::System},
    {"OperatorError", Inhibit::OperatorError}};

const std::map<std::string, Tn3270e::Mode> kModes = {
    {"Nvt", Tn3270e::Mode::Nvt},         {"Tn3270", Tn3270e::Mode::Tn3270}, {"Unbound", Tn3270e::Mode::Unbound},
    {"Bound", Tn3270e::Mode::Bound},     {"Sscp", Tn3270e::Mode::Sscp}};

/// Make a 5250 record with its header (RFC 1205, section 3) and with the
/// bytes that Telnet adds.
/// @param text  The operation code, then the data.
Bytes record5250(const std::string& text) {
  const Bytes data = bytes(text);
  Bytes record = bytes("00 00 12 A0 00 00 04 00 00");
  append(record, data);
  record[0] = static_cast<std::uint8_t>(record.size() >> 8);
  record[1] = static_cast<std::uint8_t>(record.size());
  Bytes out;
  for (const std::uint8_t byte : record) {
    out.insert(out.end(), byte == 0xff ? 2 : 1, byte);
  }
  append(out, bytes("IAC EOR"));
  return out;
}

}  // namespace

std::string screen_text(const Screen& screen, int row, int column, std::size_t length) {
  std::vector<DisplayCell> cells(screen.size());
  screen.render(cells);
  std::string out;
  for (std::size_t i = 0; i < length; ++i) {
    append_utf8(out, cells.at((row - 1) * screen.columns() + column - 1 + i).character);
  }
  return out;
}

std::optional<Bytes> parse_bytes(const std::string& text) {
  Bytes out;
  for (std::size_t i = 0; i < text.size();) {
    if (text[i] == ' ') {
      ++i;
      continue;
    }
    if (text[i] == '\'' || text[i] == '"') {
      const std::size_t end = text.find(text[i], i + 1);
      if (end == std::string::npos) {
        return std::nullopt;
      }
      const std::string part = text.substr(i + 1, end - i - 1);
      append(out, text[i] == '"' ? CodePage::find(37)->encode(part) : Bytes(part.begin(), part.end()));
      i = end + 1;
      continue;
    }
    const std::string word = text.substr(i, text.find(' ', i) - i);
    i += word.size();
    if (const auto name = kNames.find(word); name != kNames.end()) {
      out.push_back(name->second);
    } else if (word.size() % 2 == 0 && std::all_of(word.begin(), word.end(), [](unsigned char c) {
                 return std::isxdigit(c) != 0;
               })) {
      for (std::size_t digit = 0; digit < word.size(); digit += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoi(word.substr(digit, 2), nullptr, 16)));
      }
    } else {
      return std::nullopt;
    }
  }
  return out;
}

std::string words(openpcomm::ByteView data) {
  std::string out;
  for (const std::uint8_t byte : data) {
    constexpr char kDigits[] = "0123456789abcdef";
    out += out.empty() ? "" : " ";
    out += {kDigits[byte >> 4], kDigits[byte & 15]};
  }
  return out;
}

Bytes bytes(const std::string& text) {
  const auto out = parse_bytes(text);
  CHECK_EQ(out ? "" : text, "");
  return out.value_or(Bytes{});
}

HostScript HostScript::load(const std::string& path) {
  HostScript script;
  script.name = std::filesystem::path(path).filename().string();
  std::ifstream file(path);
  std::string line;
  for (int number = 1; std::getline(file, line); ++number) {
    const std::size_t space = line.find(' ');
    Step step{number, line.substr(0, space), space == std::string::npos ? "" : line.substr(space + 1)};
    if (step.command.empty() || step.command[0] == '#') {
      continue;
    }
    if (!script.read_option(step)) {
      script.steps.push_back(step);
    }
  }
  return script;
}

bool HostScript::read_option(const Step& step) {
  std::istringstream words(step.argument);
  auto& connection = is_printer ? options_printer5250.connection : options5250.connection;
  if (step.command == "printer") {
    is_printer = true;
  } else if (step.command == "printer-5250") {
    // The model for Host Print Transform can come after the command.
    is_printer = is_5250 = true;
    PrinterDevice device = default_printer_device();
    if (words >> device.model) {
      device.transform = true;
    }
    options_printer5250.connection.printer = used_printer_device(device);
  } else if (step.command == "display") {
    options_printer.connection.display_lu = step.argument;
  } else if (step.command == "lu" || step.command == "device") {
    auto& names = step.command == "device" ? connection.device_names
                  : is_printer             ? options_printer.connection.lu_names
                                           : options3270.lu_names;
    for (std::string item; words >> item;) {
      names.push_back(item);
    }
  } else if (step.command == "model") {
    options3270.terminal.alternate = model_size(std::stoi(step.argument));
  } else if (step.command == "functions") {
    options3270.functions = Tn3270e::Functions(std::stoul(step.argument, nullptr, 2));
  } else if (step.command == "type-5250") {
    is_5250 = true;
    options5250.terminal.model = *Model5250::find(step.argument);
  } else if (step.command == "user") {
    SignOn sign_on;
    std::string method;
    words >> sign_on.user >> sign_on.password >> method;
    sign_on.method = method == "DES" ? SignOn::Method::Des : SignOn::Method::Sha1;
    connection.sign_on = sign_on;
  } else if (step.command == "seed") {
    Block8 seed{};
    std::ranges::copy(bytes(step.argument), seed.begin());
    connection.seed = [seed] { return seed; };
  } else {
    return false;
  }
  return true;
}

std::unique_ptr<Session> HostScript::make_session() const {
  if (is_printer && is_5250) {
    return std::make_unique<PrinterSession5250>(options_printer5250);
  }
  if (is_5250) {
    return std::make_unique<Session5250>(options5250);
  }
  if (is_printer) {
    return std::make_unique<PrinterSession3270>(options_printer);
  }
  return std::make_unique<Session3270>(options3270);
}

void HostScript::play(bool byte_at_a_time) const {
  const std::unique_ptr<Session> owner = make_session();
  Session& session = *owner;
  Session::Clock::time_point now{};
  session.connected(now);
  Bytes output;
  for (const Step& step : steps) {
    // The place of the step goes into each message.
    const std::string place = name + ":" + std::to_string(step.line) + (byte_at_a_time ? " (bytes)" : "");
    const auto check = [&](const auto& actual, const auto& expected) {
      test::equal(actual, expected, step.command.c_str(), place.c_str(), step.line);
    };
    if (step.command == "host" || step.command == "record") {
      const Bytes data = step.command == "host" ? bytes(step.argument) : record5250(step.argument);
      const std::size_t part = byte_at_a_time ? 1 : data.size();
      for (std::size_t i = 0; i < data.size(); i += part) {
        session.receive(ByteView(data).subspan(i, part), now);
        append(output, session.take_output());
      }
    } else if (step.command == "negotiate") {
      // The usual start of a host with records.
      session.receive(bytes("IAC DO TERMINAL-TYPE IAC DO END-OF-RECORD IAC WILL END-OF-RECORD IAC DO BINARY IAC WILL BINARY"), now);
      session.take_output();
    } else if (step.command == "reply") {
      check(output, bytes(step.argument));
      output.clear();
    } else if (step.command == "answer") {
      check(output, record5250("00 " + step.argument));
      output.clear();
    } else if (step.command == "key") {
      const auto key = key_from_name(step.argument);
      check(key.has_value(), true);
      session.key(key.value_or(Key::Reset));
      append(output, session.take_output());
    } else if (step.command == "type") {
      for (const char c : step.argument) {
        session.type(static_cast<unsigned char>(c));
      }
      append(output, session.take_output());
    } else if (step.command == "mode") {
      const auto* display = dynamic_cast<const Session3270*>(&session);
      check(display != nullptr && display->protocol().mode() == kModes.at(step.argument), true);
    } else if (step.command == "wait") {
      now += std::chrono::seconds(std::stoi(step.argument));
    } else if (step.command == "job") {
      // The lines of the next print job, or no text if there is no job.
      std::string text;
      if (const auto job = session.take_job(now)) {
        text = openpcomm::TextOutput().write({"", job->pages});
        for (std::size_t at = 0; (at = text.find("\r\n", at)) != std::string::npos;) {
          text.replace(at, 2, at + 2 == text.size() ? "" : "/");
        }
      }
      check(text, step.argument);
    } else if (step.command == "error") {
      check(std::to_string(session.info().error_code), step.argument);
    } else if (step.command == "inhibit") {
      check(session.info().inhibit == kInhibits.at(step.argument), true);
    } else if (step.command == "lu-name") {
      check(session.info().lu_name, step.argument);
    } else if (step.command == "size") {
      const Screen& screen = session.screen();
      check(std::to_string(screen.rows()) + "x" + std::to_string(screen.columns()), step.argument);
    } else if (step.command == "screen") {
      std::istringstream in(step.argument);
      int row = 1, column = 1;
      std::string text;
      in >> row >> column;
      in.get();
      std::getline(in, text);
      // The first byte of a UTF-8 character is not 10xxxxxx.
      const auto length = std::ranges::count_if(text, [](char c) { return (c & 0xc0) != 0x80; });
      check(screen_text(session.screen(), row, column, static_cast<std::size_t>(length)), text);
    } else {
      check(step.command, "a command");
    }
  }
  // Each answer must be in the script.
  test::equal(output, Bytes{}, "the remaining output", name.c_str(), 0);
}

}  // namespace test
