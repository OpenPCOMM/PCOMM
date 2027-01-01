// SPDX-License-Identifier: AGPL-3.0-only
// An adapter of this computer, through the packet capture library: libpcap,
// or WinPcap and Npcap on Windows. The user installs the library.
#pragma once

#include <string>
#include <vector>

#include "openpcomm/sna_llc.h"

namespace openpcomm::sna {

struct PcapApi;

/// An Ethernet adapter of this computer.
class PcapPort : public FramePort {
 public:
  /// One adapter for the list of the user.
  struct Adapter {
    std::string name;         ///< The name for the library.
    std::string description;  ///< The text for the user.
  };
  /// Return true if this computer has the library.
  static bool available();
  /// Return the adapters that the user can open.
  static std::vector<Adapter> adapters();

  /// @param name     The name of the adapter.
  /// @param address  The address that this side uses. Without it, the port
  ///                 uses the address of the adapter.
  explicit PcapPort(std::string name, std::optional<MacAddress> address = std::nullopt);
  ~PcapPort() override { close(); }

  void open() override;
  void close() override;
  std::vector<Bytes> poll() override;
  void send(ByteView frame) override;
  MacAddress address() const override { return address_.value_or(MacAddress{}); }

 private:
  void fail(const std::string& error);

  std::string name_;
  std::optional<MacAddress> address_;
  void* handle_ = nullptr;  ///< The adapter in the library.
};

}  // namespace openpcomm::sna
