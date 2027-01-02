// SPDX-License-Identifier: AGPL-3.0-only
// The devices of a 3270 terminal that are programs on the computer.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// Programs that exchange structured fields with a host. The host learns
/// about them in the query reply of the terminal. Each has a number, the
/// destination/origin ID, which comes before its fields.
class FieldPrograms {
 public:
  /// The ID of a device whose query reply has no place for an ID. It gets the
  /// fields for data transfers.
  static constexpr int kNoId = 0;

  /// Add a device.
  /// @param reply  Its query reply as a structured field with its length. If
  ///               the ID in it is 0, it gets a free ID.
  /// @return The ID. There is no value if the reply is not correct or if a
  ///         device has the ID already.
  virtual std::optional<int> add(Bytes& reply) = 0;
  /// Remove a device and the data for it.
  virtual void remove(int id) = 0;
  virtual bool has(int id) const = 0;
  /// Return the size of the next message for a device: one or more
  /// structured fields.
  /// @return No value if there is none.
  virtual std::optional<std::size_t> next_size(int id) const = 0;
  /// Return the next message and remove it.
  virtual std::optional<Bytes> take(int id) = 0;

 protected:
  ~FieldPrograms() = default;
};

/// The programs of a 3270 terminal.
class AuxiliaryDevices final : public FieldPrograms {
 public:
  std::optional<int> add(Bytes& reply) override;
  void remove(int id) override { devices_.erase(id); }
  bool has(int id) const override { return devices_.contains(id); }
  std::optional<std::size_t> next_size(int id) const override;
  std::optional<Bytes> take(int id) override;
  bool empty() const { return devices_.empty(); }
  /// Return the query replies.
  std::vector<ByteView> replies() const;

  /// Start a message of the host. Its fields go to the terminal.
  void start_message() { destination_.reset(); }
  /// Do a structured field if it is for a device.
  /// @param id    The type of the field.
  /// @param data  The data after the type.
  /// @return True if the field is not for the terminal. No value if there is
  ///         no device with the ID in the field.
  std::optional<bool> receive(std::uint8_t id, ByteView data);
  /// Keep the fields of the message for the programs.
  void end_message();

  /// Make the record for the host from the message of a device.
  /// @param fields  One or more structured fields.
  static Bytes make_record(int id, ByteView fields);

 private:
  struct Device {
    Bytes reply;
    Bytes message;                ///< The fields of the message that the terminal receives.
    std::vector<Bytes> messages;  ///< The complete messages.
  };
  std::map<int, Device> devices_;
  std::optional<int> destination_;  ///< The device that gets the next fields.
};

/// Return the place of the destination/origin ID in a query reply.
/// @param reply  A structured field with its length.
/// @return No value if the reply has no such parameter.
std::optional<std::size_t> find_device_id(ByteView reply);

}  // namespace openpcomm
