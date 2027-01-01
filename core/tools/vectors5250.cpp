// SPDX-License-Identifier: AGPL-3.0-only
// Plays recorded 5250 sessions of the Solstice project and compares them
// with this terminal. docs/testing.md tells how to get the records.
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "openpcomm/session5250.h"

using namespace openpcomm;

namespace {

/// The state after one step of a recorded session.
struct State {
  int row = 0, column = 0;
  bool inhibited = false, insert = false;
  std::map<int, Bytes> rows;       ///< The rows with data. The key is the number from 1.
  std::vector<std::string> sent;   ///< The flags and the data of each record. A * at the end matches all data.
};

/// One step: its command, and the state that the reference display had.
struct Step {
  std::string command;
  State state;
};

/// A recorded session.
struct Recording {
  std::string model = "3179-2";
  std::vector<Step> steps;
};

/// Read bytes from hexadecimal digits.
Bytes from_hex(const std::string& text) {
  Bytes out;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    out.push_back(static_cast<std::uint8_t>(std::stoi(text.substr(i, 2), nullptr, 16)));
  }
  return out;
}

/// Write bytes as hexadecimal digits.
std::string to_hex(ByteView data) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  for (const std::uint8_t byte : data) {
    out += kDigits[byte >> 4];
    out += kDigits[byte & 15];
  }
  return out;
}

/// Read a file with a recorded session.
Recording read_recording(const std::string& path) {
  Recording out;
  std::ifstream file(path);
  for (std::string line; std::getline(file, line);) {
    std::istringstream in(line);
    std::string word;
    in >> word;
    if (word == "model") {
      in >> out.model;
    } else if (word == "step") {
      out.steps.push_back({line.substr(5), {}});
    } else if (!out.steps.empty()) {
      State& state = out.steps.back().state;
      std::string data;
      if (word == "cursor") {
        in >> state.row >> state.column;
      } else if (word == "inhibited") {
        in >> state.inhibited;
      } else if (word == "insert") {
        in >> state.insert;
      } else if (word == "row") {
        int number = 0;
        in >> number >> data;
        state.rows[number] = from_hex(data);
      } else if (word == "send") {
        std::string flags;
        in >> flags >> data;
        state.sent.push_back(flags + " " + data);
      }
    }
  }
  return out;
}

/// The keys with a different name in the recorded sessions.
std::optional<Key> find_key(const std::string& name) {
  static const std::map<std::string, Key> names = {
      {"enter", Key::Enter}, {"tab", Key::Tab}, {"backtab", Key::BackTab}, {"field-exit", Key::FieldExit},
      {"field-plus", Key::FieldPlus}, {"field-minus", Key::FieldMinus}, {"reset", Key::Reset}, {"home", Key::Home},
      {"up", Key::Up}, {"down", Key::Down}, {"left", Key::Left}, {"right", Key::Right},
      {"backspace", Key::Backspace}, {"insert", Key::Insert}, {"delete", Key::Delete},
      {"erase-input", Key::EraseInput}, {"erase-eof", Key::EraseEndOfField}, {"clear", Key::Clear},
      {"help", Key::Help}, {"print", Key::Print}, {"page-up", Key::RollDown}, {"page-down", Key::RollUp},
      {"attn", Key::Attention}, {"sys-req", Key::SysReq}, {"dup", Key::Duplicate}, {"pa1", Key::Pa1},
      {"pa2", Key::Pa2}, {"pa3", Key::Pa3}, {"cursor-select", Key::CursorSelect},
  };
  if (name.front() == 'F') {
    return key_from_name("Pf" + name.substr(1));
  }
  const auto found = names.find(name);
  return found == names.end() ? std::nullopt : std::optional(found->second);
}

/// A session of this project that plays a recorded session.
class Player {
 public:
  explicit Player(const std::string& model)
      : session_({.terminal = {.model = *Model5250::find(model)}, .connection = {}}) {
    const auto now = Session::Clock::now();
    session_.connected(now);
    // The usual start of a host: terminal type, records and binary data.
    session_.receive(from_hex("fffd18fffa1801fff0fffd19fffb19fffd00fffb00"), now);
    session_.take_output();
  }

  /// Do a step.
  /// @return False if this project does not have the key.
  bool play(const std::string& command) {
    std::istringstream in(command);
    std::string type, argument, data;
    in >> type >> argument >> data;
    if (type == "host") {
      const Bytes content = from_hex(data);
      Bytes record;
      append16(record, static_cast<int>(content.size()) + kHeader);
      append(record, Bytes{0x12, 0xa0, 0, 0, 4, 0, 0, from_hex(argument).front()});
      append(record, content);
      Bytes wire;
      for (const std::uint8_t byte : record) {
        wire.insert(wire.end(), byte == 0xff ? 2 : 1, byte);
      }
      append(wire, Bytes{0xff, 0xef});
      session_.receive(wire, Session::Clock::now());
    } else if (type == "type") {
      for (const char c : command.size() > 5 ? command.substr(5) : "") {
        session_.type(static_cast<unsigned char>(c));
      }
    } else if (const auto key = find_key(argument)) {
      session_.key(*key);
    } else {
      return false;
    }
    return true;
  }

  /// Return the state after a step.
  State state() {
    const auto& screen = static_cast<const Screen5250&>(session_.screen());
    const OperatorInfo info = session_.info();
    State out{info.row, info.column, info.inhibit != Inhibit::None, info.insert, {}, {}};
    for (int row = 0; row < screen.rows(); ++row) {
      Bytes cells;
      for (int column = 0; column < screen.columns(); ++column) {
        const int position = row * screen.columns() + column, in_line = position - screen.line_start();
        const auto& line = screen.line();
        cells.push_back(in_line >= 0 && in_line < static_cast<int>(line.size()) ? line[in_line].code
                                                                              : screen.cell(position).code);
      }
      out.rows[row + 1] = cells;
    }
    take_records(out.sent);
    return out;
  }

 private:
  static constexpr int kHeader = 10;  ///< The length of the header of a record.

  /// Get the records that the session sent.
  void take_records(std::vector<std::string>& out) {
    Bytes record;
    const Bytes wire = session_.take_output();
    for (std::size_t i = 0; i < wire.size(); ++i) {
      if (wire[i] != 0xff) {
        record.push_back(wire[i]);
      } else if (wire[++i] == 0xff) {
        record.push_back(0xff);
      } else {
        out.push_back(to_hex(ByteView(record).subspan(7, 2)) + " " + to_hex(ByteView(record).subspan(kHeader)));
        record.clear();
      }
    }
  }

  Session5250 session_;
};

/// Return true if a row shows an operator error: an attribute and four digits.
bool is_error(const Bytes& row) {
  return (row[0] & 0xe0) == 0x20 && std::all_of(row.begin() + 1, row.begin() + 5, [](std::uint8_t code) { return code >= 0xf0; });
}

/// Return the differences between two states, or an empty text.
/// @param ours     The state of this project.
/// @param theirs   The state of the reference display.
/// @param columns  The number of columns of the screen.
std::string compare(State ours, State theirs, int columns) {
  std::ostringstream out;
  if (ours.row != theirs.row || ours.column != theirs.column) {
    out << "    cursor: ours " << ours.row << ',' << ours.column << " reference " << theirs.row << ',' << theirs.column << '\n';
  }
  if (ours.inhibited != theirs.inhibited) {
    out << "    inhibited: ours " << ours.inhibited << " reference " << theirs.inhibited << '\n';
  }
  if (ours.insert != theirs.insert) {
    out << "    insert: ours " << ours.insert << " reference " << theirs.insert << '\n';
  }
  // Some displays show errors in a row below the screen.
  const bool message_row = theirs.rows.contains(static_cast<int>(ours.rows.size()) + 1);
  for (auto& [number, cells] : ours.rows) {
    Bytes other = theirs.rows.contains(number) ? theirs.rows[number] : Bytes(static_cast<std::size_t>(columns));
    if (number == 1 && cells[0] == 0 && other[0] == 0x20) {
      other[0] = 0;
    }
    if (is_error(cells) && (message_row || is_error(other))) {
      const Bytes& code = message_row ? theirs.rows.rbegin()->second : other;
      if (std::equal(cells.begin() + 1, cells.begin() + 5, code.begin() + 1)) {
        continue;
      }
    }
    if (cells != other) {
      const auto trim = [](Bytes row) {
        while (!row.empty() && row.back() == 0) {
          row.pop_back();
        }
        return to_hex(row);
      };
      out << "    row " << number << ": ours      " << trim(cells) << "\n           reference " << trim(other) << '\n';
    }
  }
  const auto equal = [](const std::string& a, const std::string& b) {
    return b.ends_with('*') ? a.starts_with(b.substr(0, b.size() - 1)) : a == b;
  };
  if (!std::ranges::equal(ours.sent, theirs.sent, equal)) {
    const auto join = [](const std::vector<std::string>& records) {
      std::string text;
      for (const std::string& record : records) {
        text += "[" + record + "] ";
      }
      return text;
    };
    out << "    sent: ours      " << join(ours.sent) << "\n          reference " << join(theirs.sent) << '\n';
  }
  return out.str();
}

}  // namespace

/// The arguments are the files of the recorded sessions.
int main(int argc, char** argv) {
  int same = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string path = argv[i];
    const Recording recording = read_recording(path);
    Player player(recording.model);
    std::string found;
    int number = 0;
    for (const Step& step : recording.steps) {
      ++number;
      if (!player.play(step.command)) {
        found += "  step " + std::to_string(number) + ": " + step.command + ": no such key\n";
        break;
      }
      const State ours = player.state();
      const std::string text = compare(ours, step.state, static_cast<int>(ours.rows.at(1).size()));
      if (!text.empty()) {
        found += "  step " + std::to_string(number) + ": " + step.command + '\n' + text;
      }
    }
    same += found.empty();
    std::cout << (found.empty() ? "SAME  " : "DIFF  ") << path.substr(path.rfind('/') + 1) << '\n' << found;
  }
  std::cout << same << " of " << argc - 1 << " sessions are the same\n";
  return same == argc - 1 ? 0 : 1;
}
