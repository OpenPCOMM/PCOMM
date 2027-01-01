// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/sna_link.h"

#include "openpcomm/sna_bind.h"

namespace openpcomm::sna {

namespace {

/// The steps of the exchange between two nodes of type 2.1.
enum class Exchange : std::uint8_t { Proceeds = 1, Starts = 2, WhileActive = 3 };
constexpr std::uint8_t kPeerFormat = 0x32;
constexpr std::size_t kState = 9, kProgress = 12, kGroup = 16, kRole = 19;

}  // namespace

Bytes product_identifier() {
  // A program that is not from IBM, with its name.
  const Bytes name = to_ebcdic("OPENPCOMM");
  Bytes field;
  append_vector(field, VectorForm::LengthFirst, 0x06, name);
  Bytes data{0x0c};
  append(data, field);
  Bytes out;
  append_vector(out, VectorForm::LengthFirst, 0x11, data);
  return out;
}

int NodeIdentity::group_of(ByteView received) {
  return received.size() > kGroup && (received[0] & 0x0f) == (kPeerFormat & 0x0f) ? received[kGroup] : 0;
}

bool NodeIdentity::is_complete(ByteView received) {
  constexpr int kPrimary = 0x10, kRoles = 0x30;
  return received.size() > kRole && group_of(received) != 0 && (received[kRole] & kRoles) == kPrimary;
}

Bytes NodeIdentity::exchange_id(std::size_t maximum, ByteView received) const {
  if (is_peer()) {
    return exchange_peer_id(maximum, received);
  }
  const bool controller = type == NodeType::Type1;
  // A node of type 2 sends a fixed format. A 5250 controller sends its
  // length, the longest frame, and that it does not use segments.
  Bytes out = controller ? Bytes{0x11, 0x14} : Bytes{0x02, 0x00};
  append32(out, value());
  if (controller) {
    append(out, Bytes{0x00, 0x00, 0x00, 0x30});
    append16(out, static_cast<int>(maximum));
    out.resize(out[1]);
  }
  return out;
}

/// Return the format 3 of a node of type 2.1. This node is always the
/// secondary station, as an IBM 5494.
Bytes NodeIdentity::exchange_peer_id(std::size_t maximum, ByteView received) const {
  const bool has_step = received.size() > kGroup;
  const auto before = static_cast<Exchange>(has_step ? received[kState] >> 2 & 3 : 0);
  const Exchange step = !has_step                         ? Exchange::Starts
                        : before == Exchange::WhileActive ? Exchange::WhileActive
                                                          : Exchange::Proceeds;
  Bytes out{kPeerFormat, 0x00};
  append32(out, value());
  // No INIT-SELF, no parts of a BIND, and no ACTPU on this link.
  const int services = end_node ? 0x32 : 0x00;
  append(out, Bytes{0x00, 0x00, 0xb0, static_cast<std::uint8_t>(0x80 | services | static_cast<int>(step) << 2)});
  out.resize(kGroup);
  if (tells_end && step == Exchange::Proceeds) {
    out[kProgress] = is_complete(received) ? 0xc0 : 0x80;
  }
  // The host selects the number of the connection.
  out.push_back(static_cast<std::uint8_t>(group_of(received)));
  // A link that is not a channel, its role and its longest part.
  append(out, Bytes{0x01, 0x0b, static_cast<std::uint8_t>(balanced ? 0x41 : 0x00), 0x00});
  append16(out, static_cast<int>(maximum));
  append(out, Bytes{0x00, 0x00, 0x00, 0x00, 0x07, 0x00});
  Bytes product{0x00};
  append(product, product_identifier());
  append_vector(out, VectorForm::KeyFirst, vector::kProductSet, product);
  Bytes name{0xf4};
  append(name, to_ebcdic(control_point));
  append_vector(out, VectorForm::KeyFirst, vector::kNetworkName, name);
  append(out, step == Exchange::Starts ? start_vectors : proceed_vectors);
  out[1] = static_cast<std::uint8_t>(out.size());
  return out;
}

}  // namespace openpcomm::sna
