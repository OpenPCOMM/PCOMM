// SPDX-License-Identifier: AGPL-3.0-only
#include "sna_dialogs.h"

#include <algorithm>

#include "../res/resource.h"
#include "language.h"
#include "openpcomm/codepage.h"
#include "openpcomm/keypad.h"
#include "openpcomm/sna_pcap.h"
#include "text.h"

namespace openpcomm {

namespace {

constexpr UINT_PTR kStatusTimer = 1;
constexpr UINT kStatusTime = 500;

/// Return true if a session is for an IBM i host.
bool is_5250(SessionType type) { return type == SessionType::Display5250 || type == SessionType::Printer5250; }

/// Return the name of a host application for the user.
/// @param name  The name in EBCDIC.
CString application_text(const Bytes& name) {
  std::string out;
  for (const std::uint8_t byte : name) {
    const char32_t character = CodePage::find(37)->to_unicode(byte);
    out.push_back(character > U' ' && character < 0x7f ? static_cast<char>(character) : '?');
  }
  return to_window(out);
}

/// Return the name of a type of unit.
CString type_text(sna::LuType type) {
  switch (type) {
    case sna::LuType::CharacterPrinter: return tr("3270 printer, LU 1");
    case sna::LuType::Display: return tr("3270 display, LU 2");
    case sna::LuType::DataStreamPrinter: return tr("3270 printer, LU 3");
    case sna::LuType::Printer5250: return tr("5250 printer, LU 4");
    default: return tr("5250 display, LU 7");
  }
}

/// Return the state of a unit.
CString unit_text(const sna::LuStatus& unit) {
  if (unit.bound) {
    return unit.application.empty() ? type_text(unit.type)
                                    : type_text(unit.type) + _T(", ") + application_text(unit.application);
  }
  if (!unit.active) {
    return tr("the host did not activate it");
  }
  return unit.in_use ? tr("active, without an application") : tr("active, without a session of this program");
}

/// Return the host of a node and the type of its connection.
CString host_text(const sna::NodeTable::Entry& entry) {
  const CString host = to_window(entry.host);
  switch (entry.settings.link) {
    case SnaLinkType::Ethernet: return tr("Host %1 on Ethernet", host);
    case SnaLinkType::Enterprise: return tr("Host %1 on Enterprise Extender", host);
    case SnaLinkType::AnyNet: return tr("Host %1 on AnyNet", host);
    default: return tr("Host %1 on an SDLC line", host);
  }
}

/// Return the state of a node.
CString node_text(const sna::Node::Status& status) {
  switch (status.link) {
    case LinkState::Closed: return tr("There is no connection.");
    case LinkState::Connecting: return tr("The program waits for the host.");
    case LinkState::Failed: return translated(status.error);
    default: return status.active ? tr("The host activated the node.") : tr("The host did not activate the node.");
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// SnaDialog

BEGIN_MESSAGE_MAP(SnaDialog, CDialog)
  ON_BN_CLICKED(IDC_SNA_PEER, OnPeer)
END_MESSAGE_MAP()

SnaDialog::SnaDialog(Profile& profile, CWnd* parent) : ProfileDialog(IDD_SNA, profile, parent) {}

/// Show a number with hexadecimal digits.
void SnaDialog::show_hex(int id, int value, const TCHAR* format) {
  CString text;
  text.Format(format, value);
  SetDlgItemText(id, text);
}

BOOL SnaDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const SnaSettings& sna = profile_.sna;
  const bool ethernet = sna.link == SnaLinkType::Ethernet;
  SetDlgItemInt(IDC_SNA_UNIT, static_cast<UINT>(sna.unit), FALSE);
  if (sna.block != 0) {
    show_hex(IDC_SNA_BLOCK, sna.block, _T("%03X"));
  }
  show_hex(IDC_SNA_NUMBER, sna.number, _T("%05X"));
  if (sna.maximum != 0) {
    SetDlgItemInt(IDC_SNA_MAXIMUM, static_cast<UINT>(sna.maximum), FALSE);
  }

  // The list has the names for the user. An adapter that is not there now
  // stays in the settings.
  for (const sna::PcapPort::Adapter& adapter : sna::PcapPort::adapters()) {
    add_item(IDC_SNA_ADAPTER, to_window(adapter.description), static_cast<int>(adapters_.size()));
    adapters_.push_back(adapter.name);
  }
  if (!sna.adapter.empty() && std::ranges::count(adapters_, sna.adapter) == 0) {
    add_item(IDC_SNA_ADAPTER, to_window(sna.adapter), static_cast<int>(adapters_.size()));
    adapters_.push_back(sna.adapter);
  }
  const auto found = std::ranges::find(adapters_, sna.adapter);
  select_data(IDC_SNA_ADAPTER, found == adapters_.end() ? 0 : static_cast<int>(found - adapters_.begin()));
  SetDlgItemText(IDC_SNA_HOST_ADDRESS, to_window(sna.host_address));
  SetDlgItemText(IDC_SNA_OWN_ADDRESS, to_window(sna.own_address));
  show_hex(IDC_SNA_HOST_SAP, sna.host_service, _T("%02X"));

  SetDlgItemText(IDC_HOST, to_window(profile_.host));
  SetDlgItemInt(IDC_PORT, static_cast<UINT>(profile_.port), FALSE);
  show_hex(IDC_SNA_STATION, sna.station, _T("%02X"));
  CheckDlgButton(IDC_AUTO_CONNECT, profile_.auto_connect);
  CheckDlgButton(IDC_AUTO_RECONNECT, profile_.auto_reconnect);

  for (const int id : {IDC_SNA_ADAPTER, IDC_SNA_HOST_ADDRESS, IDC_SNA_OWN_ADDRESS, IDC_SNA_HOST_SAP}) {
    GetDlgItem(id)->EnableWindow(ethernet);
  }
  GetDlgItem(IDC_HOST)->EnableWindow(!ethernet);
  for (const int id : {IDC_PORT, IDC_SNA_STATION}) {
    GetDlgItem(id)->EnableWindow(sna.link == SnaLinkType::Sdlc);
  }
  CheckDlgButton(IDC_SNA_PEER, sna.uses_peer());
  GetDlgItem(IDC_SNA_PEER)->EnableWindow(!sna.needs_peer());
  SetDlgItemText(IDC_SNA_NAME, to_window(sna.name));
  SetDlgItemText(IDC_SNA_HOST_NAME, to_window(sna.host_name));
  SetDlgItemText(IDC_SNA_MODE, to_window(sna.mode));
  OnPeer();
  if (ethernet && !sna::PcapPort::available()) {
#ifdef _WIN32
    SetDlgItemText(IDC_SNA_NOTE, tr("SNA on Ethernet needs the program Npcap or WinPcap."));
#else
    SetDlgItemText(IDC_SNA_NOTE, tr("SNA on Ethernet needs the library libpcap."));
#endif
  }
  return TRUE;
}

/// Permit the names only for LU 6.2.
void SnaDialog::OnPeer() {
  const bool peer = IsDlgButtonChecked(IDC_SNA_PEER) != 0;
  GetDlgItem(IDC_SNA_NAME)->EnableWindow(peer);
  GetDlgItem(IDC_SNA_HOST_NAME)->EnableWindow(peer);
  GetDlgItem(IDC_SNA_MODE)->EnableWindow(peer && is_5250(profile_.type));
}

/// Read the values for LU 6.2.
/// @param sna  Gets the values.
/// @return False if the user must correct a name.
bool SnaDialog::read_names(SnaSettings& sna) {
  sna.peer = !sna.needs_peer() && IsDlgButtonChecked(IDC_SNA_PEER) != 0 ? 1 : 0;
  // Old versions of Windows do not change the text to capital letters.
  const auto read = [this](int id) { return from_window(trimmed_text(id).MakeUpper()); };
  sna.name = read(IDC_SNA_NAME);
  sna.host_name = read(IDC_SNA_HOST_NAME);
  sna.mode = read(IDC_SNA_MODE);
  if (!sna.uses_peer()) {
    return true;
  }
  const CString message = tr("Enter a network name and a node name with a period between them, for example NET.NAME.");
  if (!SnaSettings::is_complete_name(sna.name)) {
    refuse(IDC_SNA_NAME, message);
    return false;
  }
  if (!SnaSettings::is_complete_name(sna.host_name)) {
    refuse(IDC_SNA_HOST_NAME, message);
    return false;
  }
  return true;
}

/// Read a number with hexadecimal digits.
/// @return No value if the number is not correct.
std::optional<int> SnaDialog::read_hex(int id, int lowest, int highest) {
  const auto value = read_number(from_window(trimmed_text(id)), 16);
  return value && *value >= lowest && *value <= highest ? value : std::nullopt;
}

/// Tell the user that a value is not correct.
void SnaDialog::refuse(int id, const CString& message) {
  MessageBox(message, tr("SNA Parameters"), MB_ICONEXCLAMATION);
  GetDlgItem(id)->SetFocus();
}

void SnaDialog::OnOK() {
  SnaSettings sna = profile_.sna;
  const int first = is_5250(profile_.type) ? 0 : 1, last = is_5250(profile_.type) ? 62 : 254;
  BOOL good = FALSE;
  sna.unit = static_cast<int>(GetDlgItemInt(IDC_SNA_UNIT, &good, FALSE));
  if (!good || sna.unit < first || sna.unit > last) {
    refuse(IDC_SNA_UNIT, tr("Enter an address from %1 to %2 for the logical unit.", first, last));
    return;
  }
  const auto block = trimmed_text(IDC_SNA_BLOCK).IsEmpty() ? std::optional(0) : read_hex(IDC_SNA_BLOCK, 0, 0xfff);
  if (!block) {
    refuse(IDC_SNA_BLOCK, tr("Enter three hexadecimal digits for the block number, or nothing for the usual one."));
    return;
  }
  const auto number = read_hex(IDC_SNA_NUMBER, 0, 0xfffff);
  if (!number) {
    refuse(IDC_SNA_NUMBER, tr("Enter five hexadecimal digits for the number of the node."));
    return;
  }
  const bool usual = trimmed_text(IDC_SNA_MAXIMUM).IsEmpty();
  const int maximum = usual ? 0 : static_cast<int>(GetDlgItemInt(IDC_SNA_MAXIMUM, nullptr, FALSE));
  if (!usual && (maximum < 265 || maximum > 4105)) {
    refuse(IDC_SNA_MAXIMUM, tr("Enter a length from 265 to 4105 for MAXDATA, or nothing for the usual one."));
    return;
  }
  sna.maximum = maximum;
  sna.block = *block;
  sna.number = *number;

  std::string host = profile_.host;
  int port = profile_.port;
  if (sna.link == SnaLinkType::Ethernet) {
    const auto service = read_hex(IDC_SNA_HOST_SAP, 4, 0xec);
    sna.host_address = from_window(trimmed_text(IDC_SNA_HOST_ADDRESS));
    sna.own_address = from_window(trimmed_text(IDC_SNA_OWN_ADDRESS));
    if (!sna::read_mac_address(sna.host_address)) {
      refuse(IDC_SNA_HOST_ADDRESS, tr("Enter the address of the host adapter with 12 hexadecimal digits."));
      return;
    }
    if (!sna.own_address.empty() && !sna::read_mac_address(sna.own_address)) {
      refuse(IDC_SNA_OWN_ADDRESS,
             tr("Enter your address with 12 hexadecimal digits, or nothing for the address of the adapter."));
      return;
    }
    if (!service || *service % 4 != 0) {
      refuse(IDC_SNA_HOST_SAP, tr("Enter a service access point from 04 to EC that is a multiple of 4."));
      return;
    }
    sna.host_service = *service;
    if (!adapters_.empty()) {
      sna.adapter = adapters_[static_cast<std::size_t>(selected_data(IDC_SNA_ADAPTER))];
    }
  } else {
    host = from_window(trimmed_text(IDC_HOST));
    port = static_cast<int>(GetDlgItemInt(IDC_PORT, nullptr, FALSE));
    if (host.empty()) {
      refuse(IDC_HOST, tr("Enter the name or the address of the host."));
      return;
    }
  }
  if (sna.link == SnaLinkType::Sdlc) {
    const auto station = read_hex(IDC_SNA_STATION, 1, 0xfe);
    if (port < 1 || port > 65535) {
      refuse(IDC_PORT, tr("Enter a port from 1 to 65535."));
      return;
    }
    if (!station) {
      refuse(IDC_SNA_STATION, tr("Enter a station address from 01 to FE."));
      return;
    }
    sna.station = *station;
  }
  if (!read_names(sna)) {
    return;
  }
  profile_.sna = sna;
  profile_.host = host;
  profile_.port = port;
  profile_.auto_connect = IsDlgButtonChecked(IDC_AUTO_CONNECT) != 0;
  profile_.auto_reconnect = IsDlgButtonChecked(IDC_AUTO_RECONNECT) != 0;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// SnaStatusDialog

BEGIN_MESSAGE_MAP(SnaStatusDialog, CDialog)
  ON_WM_TIMER()
END_MESSAGE_MAP()

SnaStatusDialog::SnaStatusDialog(const sna::NodeTable& nodes, CWnd* parent)
    : Dialog(IDD_SNA_STATUS, parent), nodes_(nodes) {}

BOOL SnaStatusDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  show();
  SetTimer(kStatusTimer, kStatusTime, nullptr);
  return TRUE;
}

void SnaStatusDialog::OnTimer(UINT_PTR) { show(); }

/// Show the state of each node. The text changes only if the state changed.
void SnaStatusDialog::show() {
  CString text;
  for (const sna::NodeTable::Entry& entry : nodes_.nodes()) {
    const sna::Node::Status status = entry.node->status();
    if (!text.IsEmpty()) {
      text += _T("\r\n");
    }
    text += host_text(entry) + _T("\r\n  ") + node_text(status) + _T("\r\n");
    for (const sna::LuStatus& unit : status.units) {
      text += _T("  ") + tr("Logical unit %1: %2", sna::host_address(entry.node->type(), unit.address), unit_text(unit)) +
              _T("\r\n");
    }
  }
  if (text.IsEmpty()) {
    text = tr("No session uses SNA.");
  }
  if (text != text_) {
    text_ = text;
    SetDlgItemText(IDC_SNA_STATUS, text);
  }
}

}  // namespace openpcomm
