// SPDX-License-Identifier: AGPL-3.0-only
// A server with the data formats of IBM i for the tests. It has one table.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "openpcomm/codepage.h"
#include "openpcomm/ddm.h"
#include "openpcomm/link.h"

namespace test {

using openpcomm::ByteView;
using openpcomm::Bytes;
using openpcomm::Ddm;
using openpcomm::DdmMessage;
using openpcomm::DdmParameters;

/// Change hexadecimal digits to bytes. Spaces are permitted.
inline Bytes hex(const std::string& text) {
  Bytes out;
  std::string digits;
  for (const char c : text) {
    if (c != ' ' && c != '\n') {
      digits += c;
    }
  }
  for (std::size_t i = 0; i + 1 < digits.size(); i += 2) {
    out.push_back(static_cast<std::uint8_t>(std::stoi(digits.substr(i, 2), nullptr, 16)));
  }
  return out;
}

/// Change text to EBCDIC.
inline Bytes ebcdic(const std::string& text) { return openpcomm::CodePage::find(37)->encode(text); }

/// What the server received and how it answers.
struct ServerState {
  std::vector<Ddm> commands;
  std::vector<std::string> statements;
  std::vector<Bytes> rows;       ///< The objects FDODTA.
  std::vector<Bytes> sections;   ///< The names of the packages.
  Bytes first;                   ///< The first data from the program.
  bool has_package = true;
  int security_code = 0;
  bool cancels = false;          ///< True to end the unit of work after an error.
  Bytes mechanisms = hex("0003");
  int bad_row = 0;               ///< The number of the row that the table does not accept.
  std::size_t part = 100000;     ///< The server gives its data in parts of this size.
  Bytes description;             ///< The object QRYDSC.
  Bytes columns;                 ///< The object SQLDARD.
  std::vector<Bytes> blocks;     ///< The objects QRYDTA.
  std::size_t next_block = 0;
};

/// The network connection to the server.
class FakeServer final : public openpcomm::Link {
 public:
  explicit FakeServer(std::shared_ptr<ServerState> state) : server_(std::move(state)) {}

  void open() override { set_state(openpcomm::LinkState::Connecting); }
  void close() override { set_state(openpcomm::LinkState::Closed); }
  std::vector<std::uint8_t> poll() override {
    set_state(openpcomm::LinkState::Open);
    const auto size = std::min(out_.size(), server_->part);
    std::vector<std::uint8_t> data(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(size));
    out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(size));
    return data;
  }
  void send(std::span<const std::uint8_t> data) override {
    if (server_->first.empty()) {
      server_->first.assign(data.begin(), data.end());
    }
    reader_.add(data);
    while (const auto message = reader_.next()) {
      answer(*message);
    }
    openpcomm::append(out_, reply_.take());
  }

 private:
  /// Return the object SQLCARD for an error or for changed rows.
  static Bytes result(int code, const std::string& state, const std::string& tokens, int rows) {
    Bytes out = {0x00};
    openpcomm::append16(out, code >> 16);
    openpcomm::append16(out, code);
    openpcomm::append(out, ebcdic(state + "QSQ07040"));
    out.push_back(0x00);
    for (int i = 1; i <= 6; ++i) {
      openpcomm::append16(out, 0);
      openpcomm::append16(out, i == 3 ? rows : 0);
    }
    openpcomm::append(out, ebcdic(std::string(11, ' ')));
    openpcomm::append16(out, 0);
    openpcomm::append16(out, static_cast<int>(tokens.size()));
    openpcomm::append(out, ebcdic(tokens));
    openpcomm::append16(out, 0);
    out.push_back(0xff);
    return out;
  }

  void object(Ddm code, ByteView data) { reply_.object(code).data(data); }

  void answer(const DdmMessage& message) {
    const DdmParameters values(message.data);
    if (message.code != Ddm::SqlStatement && message.code != Ddm::SqlData) {
      server_->commands.push_back(message.code);
      command_ = message.code;
      const auto package = values.get(Ddm::PackageSection);
      server_->sections.emplace_back(package.begin(), package.end());
    }
    switch (message.code) {
      case Ddm::ExchangeAttributes:
        reply_.command(Ddm::ExchangeAttributesReply).bytes(Ddm::ManagerLevels, hex("1403 0007 2407 0007"));
        break;
      case Ddm::AccessSecurity:
        reply_.command(Ddm::AccessSecurityReply).bytes(Ddm::SecurityMechanism, server_->mechanisms);
        break;
      case Ddm::SecurityCheck:
        reply_.command(Ddm::SecurityCheckReply)
            .number(Ddm::SeverityCode, server_->security_code != 0 ? 8 : 0, 2)
            .number(Ddm::SecurityCheckCode, static_cast<unsigned>(server_->security_code), 1);
        break;
      case Ddm::AccessDatabase:
        if (server_->security_code == 0) {
          reply_.command(Ddm::AccessDatabaseReply)
              .text(Ddm::ProductId, "QSQ07040")
              .text(Ddm::TypeDefinition, "QTDSQL400")
              .begin(Ddm::TypeOverrides)
              .number(Ddm::SingleByteCcsid, 37, 2)
              .number(Ddm::DoubleByteCcsid, 13488, 2)
              .number(Ddm::MixedByteCcsid, 37, 2)
              .end();
        }
        break;
      case Ddm::EndBind:
        server_->has_package = true;
        object(Ddm::SqlState, hex("ff"));
        break;
      case Ddm::OpenQuery:
        if (server_->has_package) {
          reply_.command(Ddm::OpenQueryReply).number(Ddm::QueryInstance, 77, 8);
          object(Ddm::QueryDescription, server_->description);
          give_block();
        } else {
          object(Ddm::SqlState, result(-805, "51002", "OPENPCOMM", 0));
        }
        break;
      case Ddm::ContinueQuery:
        give_block();
        break;
      case Ddm::SqlStatement:
        // The text is after the byte for NULL and the length.
        server_->statements.emplace_back(message.data.begin() + 5, message.data.end() - 1);
        if (!server_->has_package) {
          object(Ddm::SqlState, result(-805, "51002", "OPENPCOMM", 0));
        } else if (server_->statements.back().starts_with("SELECT")) {
          object(Ddm::SqlDescription, server_->columns);
        } else if (server_->statements.back().find("NOTHERE") != std::string::npos) {
          reply_.command(Ddm::SqlError).number(Ddm::SeverityCode, 8, 2);
          object(Ddm::SqlState, result(-204, "42704", "MYLIB" + std::string(1, '\x14') + "NOTHERE", 0));
        } else {
          object(Ddm::SqlState, hex("ff"));
        }
        break;
      case Ddm::SqlData: {
        const auto data = values.get(Ddm::DataValues);
        server_->rows.emplace_back(data.begin(), data.end());
        const bool bad = static_cast<int>(server_->rows.size()) == server_->bad_row;
        if (bad && server_->cancels) {
          reply_.command(Ddm::AbnormalEndOfWork).number(Ddm::SeverityCode, 8, 2);
        }
        object(Ddm::SqlState, bad ? result(-803, "23505", "", 0) : result(0, "00000", "", 1));
        break;
      }
      case Ddm::CloseQuery:
      case Ddm::BeginBind:
      case Ddm::Commit:
        object(Ddm::SqlState, hex("ff"));
        break;
      default:
        break;
    }
  }

  void give_block() {
    if (server_->next_block < server_->blocks.size()) {
      object(Ddm::QueryData, server_->blocks[server_->next_block++]);
    }
    if (server_->next_block == server_->blocks.size()) {
      reply_.command(Ddm::EndOfQuery).number(Ddm::SeverityCode, 4, 2);
      object(Ddm::SqlState, result(100, "02000", "", 0));
    }
  }

  std::shared_ptr<ServerState> server_;
  openpcomm::DdmReader reader_;
  openpcomm::DdmWriter reply_;
  Ddm command_{};
  Bytes out_;
};

}  // namespace test
