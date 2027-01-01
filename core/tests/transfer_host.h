// SPDX-License-Identifier: AGPL-3.0-only
// A host with the program IND$FILE, for tests and for measurements. It
// operates on a terminal directly, without a connection.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "openpcomm/ind_file.h"
#include "openpcomm/terminal3270.h"

namespace test {

/// A file in the memory.
class MemoryFile final : public openpcomm::TransferFile {
 public:
  /// The state that stays after the transfer deleted the file object.
  struct State {
    openpcomm::Bytes data;
    bool closed = false;
    bool good = false;
    bool broken = false;  ///< True to give an error for each read and write.
  };
  /// @param state  The data. It must live longer than the file.
  explicit MemoryFile(State& state) : state_(state) {}

  std::optional<openpcomm::Bytes> read(std::size_t size) override;
  bool write(openpcomm::ByteView data) override;
  bool close(bool good) override;

 private:
  State& state_;
  std::size_t at_ = 0;
};

/// The part that is the same for the two methods.
class TransferHost {
 public:
  /// @param terminal  The terminal. It must have the transfer already.
  explicit TransferHost(openpcomm::Terminal3270& terminal) : terminal_(terminal) {}
  virtual ~TransferHost() = default;

  /// Get a file from the terminal.
  /// @return The data as it was on the line.
  virtual openpcomm::Bytes get() = 0;
  /// Send a file to the terminal.
  virtual void put(openpcomm::ByteView data) = 0;
  /// End the transfer.
  /// @param message  The last message, in ASCII.
  virtual void finish(const std::string& message) = 0;

 protected:
  /// Send a record and return the answer.
  openpcomm::Bytes exchange(const openpcomm::Bytes& record);

 private:
  openpcomm::Terminal3270& terminal_;
};

/// The method with structured fields.
class FieldHost final : public TransferHost {
 public:
  using TransferHost::TransferHost;
  openpcomm::Bytes get() override;
  void put(openpcomm::ByteView data) override;
  void finish(const std::string& message) override;

 private:
  void insert(openpcomm::ByteView data);
};

/// The method with the screen.
class ScreenHost final : public TransferHost {
 public:
  using TransferHost::TransferHost;
  openpcomm::Bytes get() override;
  void put(openpcomm::ByteView data) override;
  void finish(const std::string& message) override;
  /// Send a control screen.
  openpcomm::Bytes control(int status, const std::string& message = {});

 private:
  openpcomm::Bytes frame(const openpcomm::Bytes& start, const openpcomm::Bytes& content);
};

}  // namespace test
