// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_nodes.h"

#include <algorithm>

#include "openpcomm/sna_anynet.h"
#include "openpcomm/sna_dlur.h"
#include "openpcomm/sna_hpr.h"
#include "openpcomm/sna_pcap.h"
#include "openpcomm/sna_sdlc.h"
#include "openpcomm/sna_workstation.h"
#include "openpcomm/tcp_link.h"

namespace openpcomm::sna {

namespace {

// The usual block numbers: a program on a personal computer, a controller
// for 5250 devices, and an IBM 5494.
constexpr std::uint16_t kComputerBlock = 0x05d, kControllerBlock = 0x045, kWorkstationBlock = 0x073;
// A 5250 controller does not accept a longer part of a message.
constexpr std::size_t kControllerMaximum = 261;

/// Return the identification of the node.
NodeIdentity identity_of(NodeType type, const SnaSettings& settings) {
  NodeIdentity out;
  out.type = type;
  out.block = settings.block != 0           ? static_cast<std::uint16_t>(settings.block)
              : type == NodeType::Type1 ? kControllerBlock
                                            : kComputerBlock;
  out.number = static_cast<std::uint32_t>(settings.number);
  if (settings.uses_peer()) {
    out.control_point = settings.name;
    out.end_node = type == NodeType::Type2;
    out.balanced = settings.link != SnaLinkType::Sdlc;
    if (type == NodeType::Type1 && settings.block == 0) {
      out.block = kWorkstationBlock;
    }
    return out;
  }
  // The number of a 5250 controller is its address on the line.
  if (type == NodeType::Type1 && out.number == 0 && settings.link == SnaLinkType::Sdlc) {
    out.number = static_cast<std::uint32_t>(settings.station);
  }
  return out;
}

/// Return the longest part of a message that the node sends.
/// @param usual  The length for this type of connection.
std::size_t maximum_of(NodeType type, const SnaSettings& settings, std::size_t usual) {
  const std::size_t out = settings.maximum == 0 ? usual : static_cast<std::size_t>(settings.maximum);
  return type == NodeType::Type1 && !settings.uses_peer() ? std::min(out, kControllerMaximum) : out;
}

}  // namespace

NodeTable::Key NodeTable::key_of(const Profile& profile) {
  const bool is5250 = profile.type == SessionType::Display5250 || profile.type == SessionType::Printer5250;
  Key out{is5250 ? NodeType::Type1 : NodeType::Type2, profile.sna, {}, 0};
  out.settings.unit = 0;
  if (profile.sna.link != SnaLinkType::Ethernet) {
    out.host = profile.host;
  }
  if (profile.sna.link == SnaLinkType::Sdlc) {
    out.port = profile.port;
  }
  return out;
}

std::unique_ptr<DataLink> NodeTable::make_frame_link(const Key& key) {
  const SnaSettings& settings = key.settings;
  if (settings.link == SnaLinkType::Sdlc) {
    SdlcLink::Options options;
    options.address = static_cast<std::uint8_t>(settings.station);
    options.identity = identity_of(key.type, settings);
    options.maximum = maximum_of(key.type, settings, options.maximum);
    return std::make_unique<SdlcLink>(std::make_unique<TcpLink>(key.host, key.port), std::make_unique<EmulatedLineCode>(),
                                      options);
  }
  LlcLink::Options options;
  options.host = read_mac_address(settings.host_address).value_or(MacAddress{});
  options.host_service = static_cast<std::uint8_t>(settings.host_service);
  options.identity = identity_of(key.type, settings);
  options.maximum = maximum_of(key.type, settings, options.maximum);
  return std::make_unique<LlcLink>(std::make_unique<PcapPort>(settings.adapter, read_mac_address(settings.own_address)),
                                   options);
}

std::unique_ptr<Carrier> NodeTable::make_carrier(const Key& key) {
  switch (key.settings.link) {
    case SnaLinkType::Enterprise: {
      LdlcLink::Options options;
      options.identity = identity_of(key.type, key.settings);
      return std::make_unique<HprCarrier>(std::make_unique<UdpPort>(key.host, LdlcLink::ports()), options);
    }
    case SnaLinkType::AnyNet:
      return std::make_unique<AnyNetCarrier>(std::make_unique<TcpPort>(key.host, mptn::kPort),
                                             std::make_unique<UdpPort>(key.host, std::vector{mptn::kPort}),
                                             AnyNetCarrier::Options{});
    default: return std::make_unique<FrameCarrier>(make_frame_link(key));
  }
}

std::unique_ptr<DataLink> NodeTable::make_data_link(const Key& key) {
  const SnaSettings& settings = key.settings;
  if (!settings.uses_peer()) {
    return make_frame_link(key);
  }
  if (key.type == NodeType::Type1) {
    WorkstationLink::Options options{settings.name, settings.host_name};
    if (!settings.mode.empty()) {
      options.mode = settings.mode;
    }
    return std::make_unique<WorkstationLink>(make_carrier(key), options);
  }
  // AnyNet has no sessions between the control points.
  return std::make_unique<DlurLink>(
      make_carrier(key), DlurLink::Options{settings.name, settings.host_name, identity_of(key.type, settings),
                                           settings.link != SnaLinkType::AnyNet});
}

std::unique_ptr<Link> NodeTable::make_link(const Profile& profile) {
  const Key key = key_of(profile);
  std::erase_if(items_, [](const Item& item) { return item.node.expired(); });
  const auto found = std::ranges::find(items_, key, &Item::key);
  std::shared_ptr<Node> node;
  if (found != items_.end()) {
    node = found->node.lock();
  } else {
    node = std::make_shared<Node>(make_data_link(key), key.type);
    items_.push_back({key, node});
  }
  const int first = key.type == NodeType::Type1 ? PathControl3::kFirstUnit : 0;
  return std::make_unique<SnaLink>(std::move(node), static_cast<std::uint8_t>(first + profile.sna.unit));
}

std::vector<NodeTable::Entry> NodeTable::nodes() const {
  std::vector<Entry> out;
  for (const Item& item : items_) {
    if (std::shared_ptr<Node> node = item.node.lock()) {
      const bool ethernet = item.key.settings.link == SnaLinkType::Ethernet;
      out.push_back({std::move(node), item.key.settings, ethernet ? item.key.settings.host_address : item.key.host});
    }
  }
  return out;
}

int host_address(NodeType type, std::uint8_t address) {
  return type == NodeType::Type1 ? address - PathControl3::kFirstUnit : address;
}

}  // namespace openpcomm::sna
