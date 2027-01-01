// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/ftp_client.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

#include "openpcomm/tcp_link.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

constexpr std::size_t kPart = 64 * 1024;       ///< The bytes that the program reads from a file.
constexpr std::size_t kMostQueue = 4 * kPart;  ///< The bytes that can wait for the network.

/// Gives a link that is open already to TlsLink, which opens its link.
class OpenLink final : public Link {
 public:
  explicit OpenLink(std::unique_ptr<Link> link) : link_(std::move(link)) {}

  void open() override {
    used_ = true;
    copy_state();
  }
  void close() override {
    // TlsLink closes its link before it opens it.
    if (used_) {
      link_->close();
    }
    copy_state();
  }
  std::vector<std::uint8_t> poll() override {
    auto out = link_->poll();
    copy_state();
    return out;
  }
  void send(std::span<const std::uint8_t> data) override { link_->send(data); }
  std::size_t unsent() const override { return link_->unsent(); }
  void finish() override { link_->finish(); }
  bool ended() const override { return link_->ended(); }
  std::unique_ptr<Link> other_port(int port) const override { return link_->other_port(port); }
  void set_window(void* window, unsigned message) override { link_->set_window(window, message); }

 private:
  void copy_state() { set_state(link_->state(), link_->error()); }

  std::unique_ptr<Link> link_;
  bool used_ = false;
};

/// Return true if the text is UTF-8.
/// @param more  Gets true if the text has characters that are not ASCII.
bool is_utf8(std::string_view text, bool& more) {
  more = false;
  while (!text.empty()) {
    const bool ascii = static_cast<unsigned char>(text[0]) < 0x80;
    const std::size_t before = text.size();
    take_utf8(text);
    more = more || !ascii;
    if (!ascii && before - text.size() == 1) {
      return false;
    }
  }
  return true;
}

std::string upper(std::string text) {
  std::ranges::transform(text, text.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
  return text;
}

}  // namespace

// ---------------------------------------------------------------------------
// FtpText

Bytes FtpText::to_host(ByteView data) {
  Bytes out;
  out.reserve(data.size() + data.size() / 16);
  for (const std::uint8_t byte : data) {
    if (byte == '\n' && !after_return_) {
      out.push_back('\r');
    }
    after_return_ = byte == '\r';
    out.push_back(byte);
  }
  return out;
}

Bytes FtpText::to_line_feeds(ByteView data, bool last) {
  Bytes out;
  out.reserve(data.size() + 1);
  for (const std::uint8_t byte : data) {
    if (after_return_ && byte != '\n') {
      out.push_back('\r');
    }
    after_return_ = byte == '\r';
    if (!after_return_) {
      out.push_back(byte);
    }
  }
  if (last && std::exchange(after_return_, false)) {
    out.push_back('\r');
  }
  return out;
}

// ---------------------------------------------------------------------------
// The connection

FtpClient::FtpClient(FtpLogin login, LinkFactory factory)
    : login_(std::move(login)),
      factory_(factory ? std::move(factory) : [](const std::string& host, int port) -> std::unique_ptr<Link> {
        return std::make_unique<TcpLink>(host, port);
      }) {}

void FtpClient::set_window(void* window, unsigned message) {
  window_ = window;
  window_message_ = message;
}

/// Return the settings for a link that starts TLS immediately.
TlsSettings FtpClient::tls_settings() const {
  TlsSettings out = login_.tls;
  out.start = TlsStart::Immediate;
  return out;
}

void FtpClient::open() {
  close();
  good_ = true;
  message_.clear();
  entries_.clear();
  problem_ = TlsProblem::None;
  reader_ = {};
  has_epsv_ = true;
  has_facts_ = utf8_ = stopped_ = false;
  type_ = 0;
  state_ = State::Starting;
  moved_ = true;
  control_ = factory_(login_.host, login_.port);
  if (login_.security == FtpSecurity::Implicit) {
    start_tls();
  } else {
    control_->set_window(window_, window_message_);
    control_->open();
  }
  // The first answer comes without a command.
  handler_ = [this](const FtpReply& reply) {
    if (!reply.good()) {
      fail(reply.text());
    } else if (login_.security != FtpSecurity::Explicit) {
      log_in();
    } else {
      send_command("AUTH TLS", [this](const FtpReply& answer) {
        if (answer.code != 234) {
          fail("The host does not have a secure connection for FTP on this port. " + answer.text());
          return;
        }
        on_open_ = [this] { log_in(); };
        control_ = std::make_unique<OpenLink>(std::move(control_));
        start_tls();
      });
    }
  };
}

/// Put TLS around the control link, and open it.
void FtpClient::start_tls() {
  auto link = std::make_unique<TlsLink>(std::move(control_), tls_settings(), login_.host);
  tls_ = link.get();
  control_ = std::move(link);
  control_->set_window(window_, window_message_);
  control_->open();
}

void FtpClient::close() {
  if (data_ != nullptr && data_->file != nullptr) {
    data_->file->close(false);
  }
  data_.reset();
  tls_ = nullptr;
  on_open_ = nullptr;
  handler_ = nullptr;
  session_.reset();
  if (control_ != nullptr) {
    control_->close();
  }
  state_ = State::Closed;
}

/// End the connection because of an error.
void FtpClient::fail(std::string message) {
  close();
  good_ = false;
  message_ = message.empty() ? "The host closed the connection." : std::move(message);
  state_ = State::Failed;
}

/// Send a command and keep the function for its answer.
/// @param line   The command with its parameters, in UTF-8.
/// @param shown  The text for the log, if the command has a secret.
void FtpClient::send_command(const std::string& line, Handler handler, const std::string& shown) {
  // A name with the end of a line would be a second command.
  if (line.find_first_of(std::string_view("\r\n\0", 3)) != std::string::npos) {
    if (data_ != nullptr && data_->file != nullptr) {
      data_->file->close(false);
    }
    data_.reset();
    finish(false, "The name has a character that FTP does not permit.");
    return;
  }
  handler_ = std::move(handler);
  if (log_) {
    log_(true, shown.empty() ? line : shown);
  }
  const std::string text = to_host(line) + "\r\n";
  control_->send({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
  moved_ = true;
}

/// Return a text in the character set of the host.
std::string FtpClient::to_host(const std::string& text) const {
  bool more = false;
  if (utf8_ || !is_utf8(text, more) || !more) {
    return text;
  }
  // An old host has names with one byte for each character.
  std::string out;
  for (std::string_view rest = text; !rest.empty();) {
    const char32_t character = take_utf8(rest);
    out += character < 0x100 ? static_cast<char>(character) : '?';
  }
  return out;
}

/// Return a text of the host in UTF-8.
std::string FtpClient::from_host(const std::string& text) {
  bool more = false;
  if (is_utf8(text, more)) {
    utf8_ = utf8_ || more;
    return text;
  }
  std::string out;
  for (const char c : text) {
    append_utf8(out, static_cast<unsigned char>(c));
  }
  return out;
}

void FtpClient::log_in() {
  send_command("USER " + login_.user, [this](const FtpReply& reply) {
    if (reply.code == 331) {
      send_command("PASS " + login_.password, [this](const FtpReply& answer) { log_in_answer(answer); }, "PASS ****");
    } else {
      log_in_answer(reply);
    }
  });
}

/// Continue after the user ID or the password.
void FtpClient::log_in_answer(const FtpReply& reply) {
  if (reply.code == 332 && !login_.account.empty()) {
    send_command("ACCT " + login_.account, [this](const FtpReply& answer) { log_in_answer(answer); }, "ACCT ****");
  } else if (reply.code == 332) {
    fail("The host asks for an account. " + reply.text());
  } else if (!reply.good()) {
    fail("The host did not accept the user ID and the password. " + reply.text());
  } else {
    prepare();
  }
}

/// Make the data connections secure, before the first one.
void FtpClient::prepare() {
  if (tls_ == nullptr) {
    ask_features();
    return;
  }
  send_command("PBSZ 0", [this](const FtpReply&) {
    send_command("PROT P", [this](const FtpReply& reply) {
      if (reply.good()) {
        ask_features();
      } else {
        fail("The host does not protect the files with TLS. " + reply.text());
      }
    });
  });
}

/// Ask for the functions of the host, and for the folder.
void FtpClient::ask_features() {
  send_command("FEAT", [this](const FtpReply& reply) {
    bool utf8 = false;
    for (const std::string& line : reply.lines) {
      const std::string feature = upper(line);
      has_facts_ = has_facts_ || (reply.good() && feature.find("MLST") != std::string::npos);
      utf8 = utf8 || (reply.good() && feature.find("UTF8") != std::string::npos);
    }
    const auto next = [this] { finish(true, {}); };
    if (!utf8) {
      ask_folder(next);
      return;
    }
    send_command("OPTS UTF8 ON", [this, next](const FtpReply&) {
      utf8_ = true;
      ask_folder(next);
    });
  });
}

/// Ask for the name of the folder.
/// @param next  The work after the answer.
void FtpClient::ask_folder(std::function<void()> next) {
  send_command("PWD", [this, next = std::move(next)](const FtpReply& reply) {
    if (reply.good()) {
      folder_ = quoted_path(from_host(reply.text()));
    }
    next();
  });
}

/// End an operation.
void FtpClient::finish(bool good, std::string message) {
  handler_ = nullptr;
  good_ = good;
  message_ = std::move(message);
  state_ = State::Ready;
  stopped_ = false;
}

void FtpClient::run(Clock::time_point now) {
  if (state_ == State::Closed || state_ == State::Failed) {
    return;
  }
  const bool busy = state_ == State::Busy;
  const auto bytes = control_->poll();
  moved_ = moved_ || !bytes.empty();
  if (tls_ != nullptr) {
    info_ = tls_->info();
    problem_ = tls_->problem();
    if (auto session = tls_->session()) {
      // The data connections can have newer ones.
      session_ = session_ ? std::move(session_) : std::move(session);
    }
  }
  if (on_open_ && control_->state() == LinkState::Open) {
    std::exchange(on_open_, nullptr)();
  }
  reader_.add(bytes);
  while (state_ != State::Closed && state_ != State::Failed) {
    const auto reply = reader_.next();
    if (!reply) {
      break;
    }
    if (log_) {
      for (const std::string& line : reply->lines) {
        log_(false, std::to_string(reply->code) + " " + from_host(line));
      }
    }
    if (reply->code == 421) {
      fail(from_host(reply->text()));
    } else if (reply->preliminary() && data_ == nullptr) {
      // The command needs more time.
    } else if (handler_) {
      // The function can put a new one in its place.
      const Handler handler = reply->preliminary() ? handler_ : std::exchange(handler_, nullptr);
      handler(*reply);
    }
  }
  if (state_ == State::Closed || state_ == State::Failed) {
    return;
  }
  if (data_ != nullptr && run_data()) {
    moved_ = true;
  }
  if (busy && state_ == State::Ready && !good_) {
    refused_ = now;
  }
  if (std::exchange(moved_, false) || control_->unsent() != 0 || state_ == State::Ready) {
    last_ = now;
  }
  if (reader_.failed()) {
    fail("The host does not use FTP on this port.");
  } else if (control_->state() == LinkState::Failed || control_->state() == LinkState::Closed) {
    // Some hosts refuse a command and then close the connection.
    const bool refused = !good_ && now - refused_ < std::chrono::seconds(2);
    fail(control_->error() + (refused ? " The last answer of the host: " + message_ : ""));
  } else if (now - last_ > kAnswerTime) {
    fail("The host does not answer.");
  }
}

// ---------------------------------------------------------------------------
// The operations

/// Start an operation.
/// @return False if the state does not permit it.
bool FtpClient::begin() {
  if (state_ != State::Ready) {
    return false;
  }
  state_ = State::Busy;
  good_ = true;
  message_.clear();
  bytes_ = 0;
  moved_ = true;
  return true;
}

/// Do a command that has only one answer.
void FtpClient::simple(const std::string& line) {
  if (begin()) {
    send_command(line, [this](const FtpReply& reply) { finish(reply.good(), from_host(reply.text())); });
  }
}

void FtpClient::change_folder(const std::string& name) {
  if (begin()) {
    send_command("CWD " + name, [this](const FtpReply& reply) {
      const std::string text = from_host(reply.text());
      if (reply.good()) {
        ask_folder([this, text] { finish(true, text); });
      } else {
        finish(false, text);
      }
    });
  }
}

void FtpClient::go_up() {
  if (begin()) {
    send_command("CDUP", [this](const FtpReply& reply) {
      const bool good = reply.good();
      ask_folder([this, good, text = from_host(reply.text())] { finish(good, text); });
    });
  }
}

void FtpClient::make_folder(const std::string& name) { simple("MKD " + name); }
void FtpClient::remove(const FtpEntry& entry) { simple((entry.folder ? "RMD " : "DELE ") + entry.name); }

void FtpClient::rename(const std::string& old_name, const std::string& new_name) {
  if (begin()) {
    send_command("RNFR " + old_name, [this, new_name](const FtpReply& reply) {
      if (!reply.intermediate()) {
        finish(false, from_host(reply.text()));
        return;
      }
      send_command("RNTO " + new_name, [this](const FtpReply& answer) { finish(answer.good(), from_host(answer.text())); });
    });
  }
}

void FtpClient::command(const std::string& line) {
  // These commands need a data connection, or they change the connection.
  constexpr std::array kOthers = {"RETR", "STOR", "STOU", "APPE", "LIST", "NLST", "MLSD", "PORT", "PASV", "EPRT",
                                  "EPSV", "AUTH", "PROT", "PBSZ", "CCC",  "USER", "PASS", "ACCT", "REIN", "QUIT",
                                  "MODE", "STRU", "REST", "RNFR", "RNTO"};
  const std::string name = upper(line.substr(0, line.find(' ')));
  if (std::ranges::find(kOthers, name) != kOthers.end()) {
    if (begin()) {
      finish(false, "You cannot use the command " + name + " here. The program sends it when it is necessary.");
    }
    return;
  }
  type_ = 0;  // The user can change the type.
  if (begin()) {
    send_command(line, [this](const FtpReply& reply) {
      const bool good = reply.good() || reply.intermediate();
      ask_folder([this, good, text = from_host(reply.text())] { finish(good, text); });
    });
  }
}

void FtpClient::list() {
  auto data = std::make_unique<Data>();
  data->is_text = true;
  start_data(has_facts_ ? "MLSD" : "LIST", std::move(data));
}

void FtpClient::receive(const std::string& name, std::unique_ptr<TransferFile> file, bool text) {
  auto data = std::make_unique<Data>();
  data->file = std::move(file);
  data->is_text = text;
  start_data("RETR " + name, std::move(data));
}

void FtpClient::send(const std::string& name, std::unique_ptr<TransferFile> file, bool text, bool append) {
  auto data = std::make_unique<Data>();
  data->file = std::move(file);
  data->is_text = text;
  data->sends = true;
  start_data((append ? "APPE " : "STOR ") + name, std::move(data));
}

// ---------------------------------------------------------------------------
// The data connection

/// Start an operation with a data connection.
/// @param line  The command that uses the connection.
/// @param data  The file and the direction.
void FtpClient::start_data(std::string line, std::unique_ptr<Data> data) {
  if (!begin()) {
    if (data->file != nullptr) {
      data->file->close(false);
    }
    return;
  }
  data_ = std::move(data);
  const auto ask_port = [this, line = std::move(line)] {
    const Handler passive = [this, line](const FtpReply& reply) { open_data(line, pasv_port(reply.text())); };
    if (!has_epsv_) {
      send_command("PASV", passive);
      return;
    }
    send_command("EPSV", [this, line, passive](const FtpReply& reply) {
      if (reply.code == 229) {
        open_data(line, epsv_port(reply.text()));
      } else {
        has_epsv_ = false;
        send_command("PASV", passive);
      }
    });
  };
  const char type = data_->is_text ? 'A' : 'I';
  if (type == type_) {
    ask_port();
    return;
  }
  send_command(std::string("TYPE ") + type, [this, type, ask_port](const FtpReply& reply) {
    if (reply.good()) {
      type_ = type;
    }
    ask_port();
  });
}

/// Connect to the port that the host gave, and send the command.
void FtpClient::open_data(const std::string& line, int port) {
  if (port == 0) {
    data_->error = "The host did not give a port for the data.";
    on_data_reply({.code = 425, .lines = {}});
    return;
  }
  // The program does not use the address in the answer. A bad host could
  // give the address of a different computer.
  data_->link = control_->other_port(port);
  if (data_->link == nullptr) {
    data_->link = factory_(login_.host, port);
  }
  if (tls_ != nullptr) {
    auto secure = std::make_unique<TlsLink>(std::move(data_->link), tls_settings(), login_.host);
    secure->resume(session_);
    data_->tls = secure.get();
    data_->link = std::move(secure);
  }
  data_->link->set_window(window_, window_message_);
  data_->link->open();
  send_command(line, [this](const FtpReply& reply) { on_data_reply(reply); });
}

/// Use an answer of the host about the data connection.
void FtpClient::on_data_reply(const FtpReply& reply) {
  if (reply.preliminary()) {
    data_->permitted = true;
    return;
  }
  const std::string text = from_host(reply.text());
  message_ = text;
  if (reply.good()) {
    data_->complete = true;
    check_data_end();
    return;
  }
  // The host has no files for a list. This is not an error.
  const bool no_files = data_->file == nullptr && reply.code == 550 && has_facts_ == false && !data_->permitted;
  const std::string cause = stopped_ ? "You stopped the transfer." : data_->error.empty() ? text : data_->error;
  if (data_->file != nullptr) {
    data_->file->close(false);
  } else {
    entries_.clear();
  }
  data_.reset();
  finish(no_files, cause);
}

/// Move the data of the second connection.
/// @return True if data moved.
bool FtpClient::run_data() {
  if (data_->link == nullptr || data_->ended) {
    return false;
  }
  Link& link = *data_->link;
  const std::size_t waiting = link.unsent();
  const auto bytes = link.poll();
  bool moved = !bytes.empty() || link.unsent() != waiting;
  if (data_->tls != nullptr) {
    if (auto session = data_->tls->session()) {
      session_ = std::move(session);
    }
  }
  const bool failed = link.state() == LinkState::Failed;
  const bool ended = failed && link.ended();
  if (!data_->sends) {
    take_data(bytes, ended);
  } else if (data_->permitted && link.state() == LinkState::Open) {
    const auto before = bytes_;
    send_file();
    moved = moved || bytes_ != before;
  }
  if (failed) {
    data_->ended = true;
    if (!ended && data_->error.empty()) {
      data_->error = "The data connection has an error. " + link.error();
    } else if (data_->sends && !data_->sent && data_->error.empty()) {
      data_->error = "The host closed the connection before the end of the file.";
    }
    check_data_end();
  }
  return moved || failed;
}

/// Use data from the host.
/// @param last  True if no more data comes.
void FtpClient::take_data(ByteView bytes, bool last) {
  bytes_ += bytes.size();
  if (data_->file == nullptr) {
    data_->list.append(bytes.begin(), bytes.end());
    return;
  }
  bool good = true;
#ifndef _WIN32
  if (data_->is_text) {
    const Bytes text = data_->text.to_line_feeds(bytes, last);
    good = text.empty() || data_->file->write(text);
  } else
#endif
  {
    static_cast<void>(last);
    good = bytes.empty() || data_->file->write(bytes);
  }
  if (!good && data_->error.empty()) {
    data_->error = "The program cannot write the file. Examine the space on the disk.";
    data_->link->close();
    data_->ended = true;
  }
}

/// Give the next parts of the file to the network.
void FtpClient::send_file() {
  while (!data_->sent && data_->link->unsent() < kMostQueue) {
    const auto part = data_->file->read(kPart);
    if (!part) {
      data_->error = "The program cannot read the file.";
      data_->link->close();
      data_->ended = true;
      return;
    }
    if (part->empty()) {
      data_->sent = true;
      data_->link->finish();
      return;
    }
    bytes_ += part->size();
    data_->link->send(data_->is_text ? ByteView(data_->text.to_host(*part)) : ByteView(*part));
  }
}

/// End the operation if the host and the data connection are complete.
void FtpClient::check_data_end() {
  if (!data_->complete) {
    return;  // The answer of the host gives the end.
  }
  // After the last answer, the host has all data of a file to send. But data
  // from the host can arrive after the answer.
  if (!data_->sends && !data_->ended) {
    return;
  }
  std::string cause = stopped_ ? "You stopped the transfer." : data_->error;
  if (cause.empty() && data_->sends && !data_->sent) {
    cause = "The host stopped the transfer before the end of the file. " + message_;
  }
  if (data_->file == nullptr) {
    if (cause.empty()) {
      const std::string text = from_host(data_->list);
      entries_ = has_facts_ ? read_ftp_facts(text) : read_ftp_list(text);
    }
  } else if (!data_->file->close(cause.empty()) && cause.empty()) {
    cause = "The program cannot write the file.";
  }
  data_.reset();
  const bool good = cause.empty();
  finish(good, good ? message_ : cause);
}

void FtpClient::stop() {
  if (data_ == nullptr || stopped_) {
    return;
  }
  // The host sees the end of the connection, and answers the command.
  stopped_ = true;
  if (data_->link != nullptr) {
    data_->link->close();
  }
  data_->ended = true;
  check_data_end();
}

// ---------------------------------------------------------------------------
// Names

bool is_text_name(const std::string& name) {
  constexpr std::array kTexts = {"TXT", "CSV", "HTM", "HTML", "XML", "JSON", "MD",  "INI", "LOG", "C",   "H",
                                 "CPP", "PY",  "SH",  "JCL",  "CBL", "COB",  "CPY", "ASM", "PLI", "REXX", "RPG",
                                 "RPGLE", "CLP", "CLLE", "SQL", "SQLRPGLE", "DSPF", "PF", "LF"};
  const auto point = name.rfind('.');
  return point != std::string::npos && std::ranges::find(kTexts, upper(name.substr(point + 1))) != kTexts.end();
}

std::string safe_file_name(const std::string& name) {
  // A name of z/OS can have quotation marks and a member in parentheses.
  std::string out = name.substr(name.find_last_of("/\\") + 1);
  std::erase(out, '\'');
  for (char& c : out) {
    if (static_cast<unsigned char>(c) < 0x20 || std::string_view("<>:\"|?*").find(c) != std::string_view::npos) {
      c = '_';
    }
  }
  while (!out.empty() && (out.back() == '.' || out.back() == ' ')) {
    out.pop_back();
  }
  // Windows uses these names for devices, also with an extension.
  const std::string base = upper(out.substr(0, out.find('.')));
  const bool numbered = base.size() == 4 && (base.starts_with("COM") || base.starts_with("LPT")) && base[3] >= '0' && base[3] <= '9';
  if (out.empty() || base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" || numbered) {
    out = "_" + out;
  }
  return out;
}

}  // namespace openpcomm
