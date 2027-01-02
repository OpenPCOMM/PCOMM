// SPDX-License-Identifier: AGPL-3.0-only
#include "dialogs.h"

#include <afxdlgs.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <utility>

#include "../res/resource.h"
#include "app.h"
#include "clipboard.h"
#include "language.h"
#include "openpcomm/contrast.h"
#include "openpcomm/version.h"
#include "security_dialogs.h"
#include "sna_dialogs.h"
#include "text.h"

namespace openpcomm {

namespace {

/// The languages of the code pages.
constexpr struct {
  int number;
  const char* name;
} kCodePageNames[] = {
    {37, "United States, Canada, Brazil"}, {273, "Germany, Austria"}, {275, "Brazil, old"},
    {277, "Denmark, Norway"}, {278, "Finland, Sweden"}, {280, "Italy"}, {284, "Spain, Latin America"},
    {285, "United Kingdom"}, {297, "France"}, {420, "Arabic"}, {424, "Hebrew"}, {500, "International"}, {803, "Hebrew, old"},
    {870, "Central Europe"}, {871, "Iceland"}, {875, "Greece"}, {880, "Cyrillic, old"}, {924, "Latin 9, euro"},
    {930, "Japan, Katakana"}, {933, "Korea"}, {935, "China, simplified"}, {937, "Taiwan, traditional Chinese"},
    {939, "Japan, Latin"}, {1364, "Korea, euro"}, {1388, "China, simplified, euro"},
    {1390, "Japan, Katakana, euro"}, {1399, "Japan, Latin, euro"},
    {1025, "Cyrillic"}, {1026, "Turkey"}, {1047, "Open systems"}, {1123, "Ukraine"},
    {1140, "United States, euro"}, {1141, "Germany, euro"}, {1142, "Denmark, Norway, euro"},
    {1143, "Finland, Sweden, euro"}, {1144, "Italy, euro"}, {1145, "Spain, euro"},
    {1146, "United Kingdom, euro"}, {1147, "France, euro"}, {1148, "International, euro"},
    {1149, "Iceland, euro"}, {1154, "Cyrillic, euro"}, {1158, "Ukraine, euro"}, {1160, "Thailand, euro"}, {12712, "Hebrew, euro"},
    {16804, "Arabic, euro"},
};

/// The names of the colors, in the order of the type Color.
constexpr const TCHAR* kColorNames[kColorCount] = {
    N_("Background (neutral)"), N_("Blue"), N_("Red"), N_("Pink"), N_("Green"), N_("Turquoise"), N_("Yellow"),
    N_("White (neutral)"), N_("Black"), N_("Deep blue"), N_("Orange"), N_("Purple"), N_("Pale green"),
    N_("Pale turquoise"), N_("Grey"), N_("Bright white"), N_("No color: input"), N_("No color: bright input"),
    N_("No color: protected"), N_("No color: bright protected")};

/// The names of the sets of characters, in the order of VtEncoding.
constexpr const TCHAR* kEncodingNames[] = {_T("ASCII"), N_("DEC Multinational"), N_("ISO 8859-1, Latin 1"),
                                           N_("ISO 8859-15, Latin 9"), _T("UTF-8")};

/// The settings of a printer session that are on or off.
constexpr struct {
  int id;
  bool HostPrintOptions::*value;
} kHostPrintFlags[] = {{IDC_HOST_SKIP_NULL_LINES, &HostPrintOptions::skip_null_lines},
                       {IDC_HOST_NULLS, &HostPrintOptions::nulls_as_spaces},
                       {IDC_HOST_FORM_FEED, &HostPrintOptions::form_feed_anywhere},
                       {IDC_HOST_FORM_FEED_SPACE, &HostPrintOptions::form_feed_uses_position},
                       {IDC_HOST_NEW_LINE, &HostPrintOptions::new_line_at_end},
                       {IDC_HOST_FIRST_FORM_FEED, &HostPrintOptions::ignore_first_form_feed},
                       {IDC_HOST_TRANSPARENT, &HostPrintOptions::ascii_transparent},
                       {IDC_HOST_ORIENT, &HostPrintOptions::auto_orient}};

/// The texts of a 5250 printer device.
constexpr struct {
  int id;
  std::string PrinterDevice::*value;
} kDeviceTexts[] = {{IDC_MESSAGE_QUEUE, &PrinterDevice::message_queue},
                    {IDC_MESSAGE_LIBRARY, &PrinterDevice::message_library},
                    {IDC_HOST_FONT, &PrinterDevice::font},
                    {IDC_PRINTER_MODEL, &PrinterDevice::model},
                    {IDC_CUSTOM_OBJECT, &PrinterDevice::custom_object},
                    {IDC_CUSTOM_LIBRARY, &PrinterDevice::custom_library}};

/// The papers of a 5250 printer device.
constexpr struct {
  int id;
  std::optional<std::uint8_t> PrinterDevice::*value;
  bool envelope;  ///< The list has envelopes.
} kDevicePapers[] = {{IDC_PAPER_1, &PrinterDevice::paper_source1, false},
                     {IDC_PAPER_2, &PrinterDevice::paper_source2, false},
                     {IDC_ENVELOPE, &PrinterDevice::envelope, true}};

/// The times of a printer session.
constexpr struct {
  int id;
  int HostPrintOptions::*value;
} kHostPrintTimes[] = {{IDC_HOST_END_TIME, &HostPrintOptions::end_seconds},
                       {IDC_HOST_JOIN_TIME, &HostPrintOptions::join_seconds}};

/// Return a size as text, for example 24x80.
CString size_text(ScreenSize size) {
  CString out;
  out.Format(_T("%dx%d"), size.rows, size.columns);
  return out;
}

COLORREF to_colorref(std::uint32_t rgb) { return RGB(rgb >> 16 & 0xff, rgb >> 8 & 0xff, rgb & 0xff); }

/// Collect the names of the fonts that have one width for all characters.
int CALLBACK add_font(const LOGFONT* font, const TEXTMETRIC*, DWORD, LPARAM parameter) {
  auto* box = reinterpret_cast<CComboBox*>(parameter);
  // A name that starts with @ is for vertical text.
  if ((font->lfPitchAndFamily & 3) == FIXED_PITCH && font->lfFaceName[0] != _T('@') &&
      box->FindStringExact(-1, font->lfFaceName) == CB_ERR) {
    box->AddString(font->lfFaceName);
  }
  return 1;
}

}  // namespace

CString code_page_name(int number) {
  CString out;
  out.Format(_T("%03d"), number);
  for (const auto& item : kCodePageNames) {
    if (item.number == number) {
      out += _T("  ") + translated(item.name);
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// ProfileDialog

void ProfileDialog::add_item(int id, const CString& text, int data) {
  auto& box = *static_cast<CComboBox*>(GetDlgItem(id));
  box.SetItemData(box.AddString(text), static_cast<DWORD_PTR>(data));
}

int ProfileDialog::selected_data(int id) {
  const auto& box = *static_cast<CComboBox*>(GetDlgItem(id));
  return static_cast<int>(box.GetItemData(box.GetCurSel()));
}

void ProfileDialog::select_data(int id, int data) {
  auto& box = *static_cast<CComboBox*>(GetDlgItem(id));
  for (int i = 0; i < box.GetCount(); ++i) {
    if (static_cast<int>(box.GetItemData(i)) == data) {
      box.SetCurSel(i);
    }
  }
}

CString ProfileDialog::trimmed_text(int id) {
  CString text;
  GetDlgItemText(id, text);
  text.TrimLeft();
  text.TrimRight();
  return text;
}

void ProfileDialog::show_sizes(const std::vector<ScreenSize>& sizes) {
  for (const ScreenSize size : sizes) {
    add_item(IDC_SCREEN_SIZE, size_text(size));
  }
  SetDlgItemText(IDC_SCREEN_SIZE, size_text(profile_.screen_size));
}

bool ProfileDialog::read_size() {
  CString text = trimmed_text(IDC_SCREEN_SIZE);
  text.MakeLower();
  ScreenSize size{0, 0};
  if (const int x = text.Find(_T('x')); x > 0) {
    size = {_ttoi(text.Left(x)), _ttoi(text.Mid(x + 1))};
  }
  const int max = Profile::max_positions(profile_.type);
  if (size.rows < 24 || size.columns < 80 || size.rows > 255 || size.columns > 255 || size.rows * size.columns > max) {
    text = tr("Enter a size of 24x80 or larger, for example 43x80. The screen can have up to %1 positions, "
                "and up to 255 rows and columns.", max);
    MessageBox(text, tr("Session Parameters"), MB_ICONEXCLAMATION);
    GetDlgItem(IDC_SCREEN_SIZE)->SetFocus();
    return false;
  }
  profile_.screen_size = size;
  return true;
}

void ProfileDialog::show_fonts(const std::string& current) {
  auto& faces = *static_cast<CComboBox*>(GetDlgItem(IDC_FACE));
  {
    CClientDC dc(this);
    ::EnumFontFamilies(dc, nullptr, reinterpret_cast<FONTENUMPROC>(add_font), reinterpret_cast<LPARAM>(&faces));
  }
  const CString name = to_window(current);
  if (faces.FindStringExact(-1, name) == CB_ERR) {
    faces.AddString(name);
  }
  faces.SetCurSel(faces.FindStringExact(-1, name));
}

void ProfileDialog::show_code_pages() {
  for (const int number : CodePage::numbers()) {
    add_item(IDC_CODE_PAGE, code_page_name(number), number);
  }
  select_data(IDC_CODE_PAGE, profile_.code_page);
}

// ---------------------------------------------------------------------------
// SessionDialog

BEGIN_MESSAGE_MAP(SessionDialog, CDialog)
  ON_BN_CLICKED(IDC_LINK_BUTTON, OnLink)
  ON_BN_CLICKED(IDC_PARAMETERS_BUTTON, OnParameters)
  ON_CBN_SELCHANGE(IDC_HOST_TYPE, OnHostType)
  ON_CBN_SELCHANGE(IDC_LINK_TYPE, OnLinkType)
END_MESSAGE_MAP()

SessionDialog::SessionDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_SESSION, copy_, parent), result_(profile), copy_(profile) {}

BOOL SessionDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  add_item(IDC_HOST_TYPE, tr("IBM mainframe, 3270 display"), static_cast<int>(SessionType::Display3270));
  add_item(IDC_HOST_TYPE, tr("IBM i, 5250 display"), static_cast<int>(SessionType::Display5250));
  add_item(IDC_HOST_TYPE, tr("Linux, UNIX or OpenVMS, VT display"), static_cast<int>(SessionType::DisplayVt));
  add_item(IDC_HOST_TYPE, tr("IBM mainframe, 3270 printer"), static_cast<int>(SessionType::Printer3270));
  add_item(IDC_HOST_TYPE, tr("IBM i, 5250 printer"), static_cast<int>(SessionType::Printer5250));
  select_data(IDC_HOST_TYPE, static_cast<int>(profile_.type));
  OnHostType();
  return TRUE;
}

/// Use the selected type of host.
void SessionDialog::OnHostType() {
  profile_.type = static_cast<SessionType>(selected_data(IDC_HOST_TYPE));
  const auto link = [this] {
    switch (profile_.type) {
      case SessionType::Display5250:
      case SessionType::Printer5250: return tr("Telnet (TN5250 and TN5250E) over TCP/IP");
      case SessionType::DisplayVt: return tr("Telnet over TCP/IP");
      default: return tr("Telnet (TN3270 and TN3270E) over TCP/IP");
    }
  };
  static_cast<CComboBox*>(GetDlgItem(IDC_LINK_TYPE))->ResetContent();
  add_item(IDC_LINK_TYPE, link(), static_cast<int>(SnaLinkType::None));
  if (profile_.type == SessionType::DisplayVt) {
    profile_.sna.link = SnaLinkType::None;
  } else {
    add_item(IDC_LINK_TYPE, tr("SNA on Ethernet (IEEE 802.2)"), static_cast<int>(SnaLinkType::Ethernet));
    add_item(IDC_LINK_TYPE, tr("SNA on the SDLC line of an emulated IBM 3705"), static_cast<int>(SnaLinkType::Sdlc));
    add_item(IDC_LINK_TYPE, tr("SNA on an IP network (Enterprise Extender)"),
             static_cast<int>(SnaLinkType::Enterprise));
    add_item(IDC_LINK_TYPE, tr("SNA on TCP/IP (AnyNet)"), static_cast<int>(SnaLinkType::AnyNet));
  }
  select_data(IDC_LINK_TYPE, static_cast<int>(profile_.sna.link));
  const ScreenSize size = profile_.screen_size;
  if (size.rows * size.columns > Profile::max_positions(profile_.type) ||
      (profile_.type == SessionType::Display5250 && std::ranges::count(Profile::sizes5250(), size) == 0)) {
    profile_.screen_size = {};
  }
  show_summary();
}

void SessionDialog::OnLinkType() {
  profile_.sna.link = static_cast<SnaLinkType>(selected_data(IDC_LINK_TYPE));
  show_summary();
}

/// Show the most important parameters next to the buttons.
void SessionDialog::show_summary() {
  CString text;
  if (profile_.host_name().empty()) {
    text = tr("There is no host name.");
  } else if (profile_.sna.active()) {
    text = tr("%1, logical unit %2", to_window(profile_.host_name()), profile_.sna.unit);
  } else {
    text = tr("%1, port %2, %3", to_window(profile_.host), profile_.port,
              profile_.tls.secure() ? tr("secure") : tr("not secure"));
  }
  SetDlgItemText(IDC_LINK_TEXT, text);
  if (profile_.type == SessionType::DisplayVt) {
    const ScreenVt::Options& terminal = profile_.vt.terminal;
    text = size_text(profile_.screen_size) + _T(", ") + to_window(terminal.machine) + _T(", ") +
           tr(kEncodingNames[static_cast<int>(terminal.encoding)]);
  } else {
    CString number;
    number.Format(_T("%03d"), profile_.code_page);
    text = tr("code page %1", number);
    if (!is_printer(profile_.type)) {
      text = size_text(profile_.screen_size) + _T(", ") + text;
    }
  }
  SetDlgItemText(IDC_PARAMETERS_TEXT, text);
}

void SessionDialog::OnLink() {
  if (profile_.sna.active()) {
    SnaDialog(profile_, this).DoModal();
  } else {
    LinkDialog(profile_, this).DoModal();
  }
  show_summary();
}

void SessionDialog::OnParameters() {
  switch (profile_.type) {
    case SessionType::Display3270: ParametersDialog(profile_, this).DoModal(); break;
    case SessionType::Display5250: Parameters5250Dialog(profile_, this).DoModal(); break;
    case SessionType::DisplayVt: ParametersVtDialog(profile_, this).DoModal(); break;
    case SessionType::Printer3270: Printer3270Dialog(profile_, this).DoModal(); break;
    case SessionType::Printer5250: Printer5250Dialog(profile_, this).DoModal(); break;
  }
  show_summary();
}

void SessionDialog::OnOK() {
  if (profile_.host_name().empty()) {
    // A session cannot start without a host.
    OnLink();
    if (profile_.host_name().empty()) {
      return;
    }
  }
  result_ = copy_;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// LinkDialog

BEGIN_MESSAGE_MAP(LinkDialog, CDialog)
  ON_CBN_SELCHANGE(IDC_SECURITY, OnSecurity)
  ON_BN_CLICKED(IDC_CERTIFICATES, OnCertificates)
END_MESSAGE_MAP()

LinkDialog::LinkDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_LINK, profile, parent), tls_(profile.tls) {}

BOOL LinkDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetDlgItemText(IDC_HOST, to_window(profile_.host));
  SetDlgItemInt(IDC_PORT, profile_.port, FALSE);
  add_item(IDC_SECURITY, tr("No security"), static_cast<int>(TlsStart::Never));
  add_item(IDC_SECURITY, tr("TLS at the start"), static_cast<int>(TlsStart::Immediate));
  add_item(IDC_SECURITY, tr("TLS after the host asks (Telnet)"), static_cast<int>(TlsStart::Telnet));
  select_data(IDC_SECURITY, static_cast<int>(tls_.start));
  GetDlgItem(IDC_CERTIFICATES)->EnableWindow(tls_.secure());
  CheckDlgButton(IDC_AUTO_CONNECT, profile_.auto_connect);
  CheckDlgButton(IDC_AUTO_RECONNECT, profile_.auto_reconnect);
  add_item(IDC_KEEP_ALIVE, tr("No"), static_cast<int>(KeepAlive::Method::None));
  add_item(IDC_KEEP_ALIVE, tr("Send No Operation"), static_cast<int>(KeepAlive::Method::NoOperation));
  add_item(IDC_KEEP_ALIVE, tr("Ask for a Timing Mark"), static_cast<int>(KeepAlive::Method::TimingMark));
  select_data(IDC_KEEP_ALIVE, static_cast<int>(profile_.keep_alive.method));
  SetDlgItemInt(IDC_KEEP_ALIVE_SECONDS, static_cast<UINT>(profile_.keep_alive.interval.count()), FALSE);
  return TRUE;
}

/// Use the selected type of security, and the usual port for it.
void LinkDialog::OnSecurity() {
  constexpr UINT kTelnetPort = 23, kSecurePort = 992;
  const auto usual = [](TlsStart start) { return start == TlsStart::Immediate ? kSecurePort : kTelnetPort; };
  const auto start = static_cast<TlsStart>(selected_data(IDC_SECURITY));
  // A port that the user selected does not change.
  if (GetDlgItemInt(IDC_PORT, nullptr, FALSE) == usual(tls_.start)) {
    SetDlgItemInt(IDC_PORT, usual(start), FALSE);
  }
  tls_.start = start;
  GetDlgItem(IDC_CERTIFICATES)->EnableWindow(tls_.secure());
}

void LinkDialog::OnCertificates() { CertificatesDialog(tls_, this).DoModal(); }

void LinkDialog::OnOK() {
  const CString host = trimmed_text(IDC_HOST);
  const UINT port = GetDlgItemInt(IDC_PORT, nullptr, FALSE);
  const UINT seconds = GetDlgItemInt(IDC_KEEP_ALIVE_SECONDS, nullptr, FALSE);
  const auto refuse = [this](int id, const TCHAR* message) {
    MessageBox(message, tr("Link Parameters"), MB_ICONEXCLAMATION);
    GetDlgItem(id)->SetFocus();
  };
  if (host.IsEmpty()) {
    refuse(IDC_HOST, tr("Enter the name or the address of the host."));
  } else if (port < 1 || port > 65535) {
    refuse(IDC_PORT, tr("Enter a port from 1 to 65535."));
  } else if (seconds < 5 || seconds > 86400) {
    refuse(IDC_KEEP_ALIVE_SECONDS, tr("Enter a time from 5 to 86400 seconds."));
  } else {
    profile_.host = from_window(host);
    profile_.port = static_cast<int>(port);
    profile_.tls = tls_;
    profile_.auto_connect = IsDlgButtonChecked(IDC_AUTO_CONNECT) != 0;
    profile_.auto_reconnect = IsDlgButtonChecked(IDC_AUTO_RECONNECT) != 0;
    profile_.keep_alive = {static_cast<KeepAlive::Method>(selected_data(IDC_KEEP_ALIVE)),
                           std::chrono::seconds(seconds)};
    CDialog::OnOK();
  }
}

void ProfileDialog::show_printer_session() {
  const CString folder = app().folder();
  for (const CString& name : files_in(folder, _T("*.ws"))) {
    if (const auto content = read_file(with_folder(name, folder)); content && is_printer(Profile::read(IniFile(*content)).type)) {
      add_item(IDC_PRINTER_SESSION, name);
    }
  }
  SetDlgItemText(IDC_PRINTER_SESSION, to_window(profile_.printer_link.file));
  CheckDlgButton(IDC_PRINTER_CLOSES, profile_.printer_link.close);
}

void ProfileDialog::read_printer_session() {
  profile_.printer_link = {from_window(trimmed_text(IDC_PRINTER_SESSION)), IsDlgButtonChecked(IDC_PRINTER_CLOSES) != 0};
}

// ---------------------------------------------------------------------------
// ParametersDialog

ParametersDialog::ParametersDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_PARAMETERS, profile, parent) {}

BOOL ParametersDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  show_sizes({{24, 80}, {32, 80}, {43, 80}, {27, 132}, {62, 160}});
  show_code_pages();
  SetDlgItemText(IDC_LU_NAMES, to_window(profile_.lu_names));
  CheckDlgButton(IDC_TN3270E, profile_.tn3270e);
  CheckDlgButton(IDC_HOST_GRAPHICS, profile_.host_graphics);
  SetDlgItemText(IDC_EXPRESS, to_window(profile_.express_application));
  show_printer_session();
  return TRUE;
}

void ParametersDialog::OnOK() {
  if (!read_size()) {
    return;
  }
  profile_.code_page = selected_data(IDC_CODE_PAGE);
  profile_.lu_names = from_window(trimmed_text(IDC_LU_NAMES));
  profile_.tn3270e = IsDlgButtonChecked(IDC_TN3270E) != 0;
  profile_.host_graphics = IsDlgButtonChecked(IDC_HOST_GRAPHICS) != 0;
  profile_.express_application = from_window(trimmed_text(IDC_EXPRESS));
  read_printer_session();
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// Parameters5250Dialog

Parameters5250Dialog::Parameters5250Dialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_PARAMETERS_5250, profile, parent) {}

BOOL Parameters5250Dialog::OnInitDialog() {
  Dialog::OnInitDialog();
  for (const ScreenSize size : Profile::sizes5250()) {
    add_item(IDC_SCREEN_SIZE, size_text(size), size.columns);
  }
  select_data(IDC_SCREEN_SIZE, profile_.screen_size.columns);
  show_code_pages();
  SetDlgItemText(IDC_LU_NAMES, to_window(profile_.lu_names));
  SetDlgItemText(IDC_PRINTER, to_window(profile_.associated_printer));
  CheckDlgButton(IDC_ENHANCED, profile_.enhanced);
  show_printer_session();
  SetDlgItemText(IDC_USER, to_window(profile_.sign_on.user));
  add_item(IDC_METHOD, tr("SHA-1 (password level 2 or 3)"), static_cast<int>(SignOn::Method::Sha1));
  add_item(IDC_METHOD, tr("DES (password level 0 or 1)"), static_cast<int>(SignOn::Method::Des));
  add_item(IDC_METHOD, tr("Kerberos, with your Windows account"), static_cast<int>(SignOn::Method::Kerberos));
  select_data(IDC_METHOD, static_cast<int>(profile_.sign_on.method));
  return TRUE;
}

void Parameters5250Dialog::OnOK() {
  constexpr int kMaxName = 10;
  for (const int id : {IDC_PRINTER, IDC_USER}) {
    if (trimmed_text(id).GetLength() > kMaxName) {
      MessageBox(tr("A name on this host has up to 10 characters."), tr("Session Parameters"), MB_ICONEXCLAMATION);
      GetDlgItem(id)->SetFocus();
      return;
    }
  }
  const auto sizes = Profile::sizes5250();
  profile_.screen_size = *std::ranges::find(sizes, selected_data(IDC_SCREEN_SIZE), &ScreenSize::columns);
  profile_.code_page = selected_data(IDC_CODE_PAGE);
  profile_.lu_names = from_window(trimmed_text(IDC_LU_NAMES));
  profile_.associated_printer = from_window(trimmed_text(IDC_PRINTER));
  profile_.enhanced = IsDlgButtonChecked(IDC_ENHANCED) != 0;
  read_printer_session();
  profile_.sign_on.user = from_window(trimmed_text(IDC_USER));
  profile_.sign_on.method = static_cast<SignOn::Method>(selected_data(IDC_METHOD));
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// The dialogs of the printer sessions

BOOL PrinterDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  show_code_pages();
  SetDlgItemText(IDC_LU_NAMES, to_window(profile_.lu_names));
  // A dialog has only the controls that its host type uses.
  for (const auto& item : kHostPrintFlags) {
    if (GetDlgItem(item.id) != nullptr) {
      CheckDlgButton(item.id, profile_.host_print.*item.value);
    }
  }
  for (const auto& item : kHostPrintTimes) {
    SetDlgItemInt(item.id, static_cast<UINT>(profile_.host_print.*item.value), FALSE);
  }
  return TRUE;
}

void PrinterDialog::OnOK() {
  constexpr UINT kMaxTime = 32767;
  HostPrintOptions print = profile_.host_print;
  for (const auto& item : kHostPrintTimes) {
    const UINT seconds = GetDlgItemInt(item.id, nullptr, FALSE);
    if (seconds > kMaxTime) {
      MessageBox(tr("Enter a time from 0 to 32767 seconds."), tr("Session Parameters"), MB_ICONEXCLAMATION);
      GetDlgItem(item.id)->SetFocus();
      return;
    }
    print.*item.value = static_cast<int>(seconds);
  }
  for (const auto& item : kHostPrintFlags) {
    if (GetDlgItem(item.id) != nullptr) {
      print.*item.value = IsDlgButtonChecked(item.id) != 0;
    }
  }
  profile_.host_print = print;
  profile_.code_page = selected_data(IDC_CODE_PAGE);
  profile_.lu_names = from_window(trimmed_text(IDC_LU_NAMES));
  CDialog::OnOK();
}

Printer3270Dialog::Printer3270Dialog(Profile& profile, CWnd* parent)
    : PrinterDialog(IDD_PRINTER_3270, profile, parent) {}

BOOL Printer3270Dialog::OnInitDialog() {
  PrinterDialog::OnInitDialog();
  CheckDlgButton(IDC_TN3270E, profile_.tn3270e);
  return TRUE;
}

void Printer3270Dialog::OnOK() {
  profile_.tn3270e = IsDlgButtonChecked(IDC_TN3270E) != 0;
  PrinterDialog::OnOK();
}

BEGIN_MESSAGE_MAP(Printer5250Dialog, PrinterDialog)
  ON_BN_CLICKED(IDC_TRANSFORM, OnTransform)
END_MESSAGE_MAP()

Printer5250Dialog::Printer5250Dialog(Profile& profile, CWnd* parent)
    : PrinterDialog(IDD_PRINTER_5250, profile, parent) {}

BOOL Printer5250Dialog::OnInitDialog() {
  PrinterDialog::OnInitDialog();
  const PrinterDevice& device = profile_.printer_device;
  for (const char* model : {"*HP4", "*HP5SI", "*HP4000", "*HPII", "*IBM42023", "*WSCST"}) {
    add_item(IDC_PRINTER_MODEL, to_window(model));
  }
  for (const auto& item : kDeviceTexts) {
    SetDlgItemText(item.id, to_window(device.*item.value));
  }
  for (const auto& item : kDevicePapers) {
    for (const PaperSource& paper : PaperSource::all()) {
      if (item.envelope ? paper.envelope : paper.sheet) {
        add_item(item.id, translated(std::string(paper.name)), paper.code);
      }
    }
    select_data(item.id, (device.*item.value).value_or(PrinterDevice::kOfModel));
  }
  CheckDlgButton(IDC_TRANSFORM, device.transform == true);
  CheckDlgButton(IDC_ASCII_899, device.ascii899 == true);
  OnTransform();
  return TRUE;
}

/// Permit changes only to the settings that the host uses.
void Printer5250Dialog::OnTransform() {
  for (const int id : {IDC_PRINTER_MODEL, IDC_PAPER_1, IDC_PAPER_2, IDC_ENVELOPE, IDC_CUSTOM_OBJECT, IDC_CUSTOM_LIBRARY, IDC_ASCII_899}) {
    GetDlgItem(id)->EnableWindow(IsDlgButtonChecked(IDC_TRANSFORM) != 0);
  }
}

void Printer5250Dialog::OnOK() {
  constexpr int kMaxName = 10;
  PrinterDevice device = profile_.printer_device;
  for (const auto& item : kDeviceTexts) {
    const CString text = trimmed_text(item.id);
    if (text.GetLength() > kMaxName && item.id != IDC_PRINTER_MODEL) {
      MessageBox(tr("A name on this host has up to 10 characters."), tr("Session Parameters"), MB_ICONEXCLAMATION);
      GetDlgItem(item.id)->SetFocus();
      return;
    }
    device.*item.value = from_window(text);
  }
  for (const auto& item : kDevicePapers) {
    device.*item.value = static_cast<std::uint8_t>(selected_data(item.id));
  }
  device.transform = IsDlgButtonChecked(IDC_TRANSFORM) != 0;
  device.ascii899 = IsDlgButtonChecked(IDC_ASCII_899) != 0;
  profile_.printer_device = device;
  PrinterDialog::OnOK();
}

// ---------------------------------------------------------------------------
// ParametersVtDialog

ParametersVtDialog::ParametersVtDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_PARAMETERS_VT, profile, parent) {}

BOOL ParametersVtDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const ScreenVt::Options& terminal = profile_.vt.terminal;
  const auto machines = VtMachine::all();
  for (int i = 0; i < static_cast<int>(machines.size()); ++i) {
    add_item(IDC_MACHINE, to_window(machines[i].name), i);
    if (terminal.machine == machines[i].name) {
      select_data(IDC_MACHINE, i);
    }
  }
  show_sizes({{24, 80}, {36, 80}, {48, 80}, {72, 80}, {144, 80}, {24, 132}, {36, 132}, {48, 132}, {72, 132}, {144, 132}});
  for (int i = 0; i < static_cast<int>(std::size(kEncodingNames)); ++i) {
    add_item(IDC_ENCODING, tr(kEncodingNames[i]), i);
  }
  select_data(IDC_ENCODING, static_cast<int>(terminal.encoding));
  SetDlgItemInt(IDC_HISTORY, static_cast<UINT>(terminal.history), FALSE);
  static_cast<CEdit*>(GetDlgItem(IDC_ANSWERBACK))->SetLimitText(ScreenVt::kMaxAnswerback);
  SetDlgItemText(IDC_ANSWERBACK, to_window(terminal.answerback));
  CheckDlgButton(IDC_BACKSPACE, profile_.vt.backspace_is_delete);
  CheckDlgButton(IDC_BITMAP_FONT, terminal.bitmap_font);
  CheckDlgButton(IDC_HOST_PRINTING, profile_.vt.host_printing);
  CheckDlgButton(IDC_LOCAL_EDITING, terminal.local_editing);
  return TRUE;
}

void ParametersVtDialog::OnOK() {
  const UINT history = GetDlgItemInt(IDC_HISTORY, nullptr, FALSE);
  if (history > static_cast<UINT>(Profile::kMaxHistory)) {
    CString text;
    text = tr("The program can keep up to %1 old rows.", Profile::kMaxHistory);
    MessageBox(text, tr("Session Parameters"), MB_ICONEXCLAMATION);
    GetDlgItem(IDC_HISTORY)->SetFocus();
    return;
  }
  if (!read_size()) {
    return;
  }
  ScreenVt::Options& terminal = profile_.vt.terminal;
  terminal.machine = VtMachine::all()[selected_data(IDC_MACHINE)].name;
  terminal.encoding = static_cast<VtEncoding>(selected_data(IDC_ENCODING));
  terminal.history = static_cast<int>(history);
  terminal.answerback = from_window(trimmed_text(IDC_ANSWERBACK));
  terminal.bitmap_font = IsDlgButtonChecked(IDC_BITMAP_FONT) != 0;
  terminal.local_editing = IsDlgButtonChecked(IDC_LOCAL_EDITING) != 0;
  profile_.vt.host_printing = IsDlgButtonChecked(IDC_HOST_PRINTING) != 0;
  profile_.vt.backspace_is_delete = IsDlgButtonChecked(IDC_BACKSPACE) != 0;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// PasswordDialog

PasswordDialog::PasswordDialog(const Profile& profile, CWnd* parent)
    : PasswordDialog(tr("Automatic Sign-On"),
                     tr("User %1 on %2", to_window(profile.sign_on.user), to_window(profile.host)),
                     tr("Use the Screen"), parent) {}

PasswordDialog::PasswordDialog(CString title, CString text, CString cancel, CWnd* parent)
    : Dialog(IDD_PASSWORD, parent), title_(std::move(title)), text_(std::move(text)), cancel_(std::move(cancel)) {}

BOOL PasswordDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetWindowText(title_);
  SetDlgItemText(IDC_USER, text_);
  SetDlgItemText(IDCANCEL, cancel_);
  if (visible_) {
    static_cast<CEdit*>(GetDlgItem(IDC_PASSWORD))->SetPasswordChar(0);
    SetDlgItemText(IDC_PASSWORD_LABEL, tr("&Text:"));
  }
  SetDlgItemText(IDC_PASSWORD, typed_);
  return TRUE;
}

void PasswordDialog::OnOK() {
  GetDlgItemText(IDC_PASSWORD, typed_);
  for (int i = 0; i < typed_.GetLength(); ++i) {
    password_ += static_cast<char>(typed_[i]);
  }
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// FontDialog

BEGIN_MESSAGE_MAP(FontDialog, CDialog)
  ON_BN_CLICKED(IDC_AUTOMATIC, OnMode)
  ON_BN_CLICKED(IDC_FIXED, OnMode)
END_MESSAGE_MAP()

FontDialog::FontDialog(Profile& profile, CWnd* parent) : ProfileDialog(IDD_FONT, profile, parent) {}

BOOL FontDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  show_fonts(profile_.appearance.font);
  CheckRadioButton(IDC_AUTOMATIC, IDC_FIXED, profile_.appearance.automatic_font ? IDC_AUTOMATIC : IDC_FIXED);
  SetDlgItemInt(IDC_HEIGHT, profile_.appearance.font_height, FALSE);
  OnMode();
  return TRUE;
}

void FontDialog::OnMode() { GetDlgItem(IDC_HEIGHT)->EnableWindow(IsDlgButtonChecked(IDC_FIXED) != 0); }

void FontDialog::OnOK() {
  const UINT height = GetDlgItemInt(IDC_HEIGHT, nullptr, FALSE);
  const bool automatic = IsDlgButtonChecked(IDC_AUTOMATIC) != 0;
  if (!automatic && (height < 4 || height > 200)) {
    MessageBox(tr("Enter a height from 4 to 200 pixels."), tr("Font"), MB_ICONEXCLAMATION);
    return;
  }
  CString face;
  GetDlgItemText(IDC_FACE, face);
  Appearance& look = profile_.appearance;
  look.font = from_window(face);
  look.automatic_font = automatic;
  if (!automatic) {
    look.font_height = static_cast<int>(height);
  }
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// ColorsDialog

BEGIN_MESSAGE_MAP(ColorsDialog, CDialog)
  ON_BN_CLICKED(IDC_CHANGE_COLOR, OnChangeColor)
  ON_LBN_DBLCLK(IDC_COLOR_LIST, OnChangeColor)
  ON_BN_CLICKED(IDC_DEFAULT_COLORS, OnDefaults)
  ON_BN_CLICKED(IDC_HIGH_CONTRAST, OnHighContrast)
  ON_WM_DRAWITEM()
END_MESSAGE_MAP()

ColorsDialog::ColorsDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_COLORS, profile, parent), list_id_(IDC_COLOR_LIST), colors_(profile.appearance.colors) {}

BOOL ColorsDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  for (const TCHAR* name : kColorNames) {
    list().AddString(name);
  }
  list().SetCurSel(0);
  return TRUE;
}

void ColorsDialog::OnDrawItem(int id, LPDRAWITEMSTRUCT item) {
  if (id != IDC_COLOR_LIST || item->itemID >= static_cast<UINT>(kColorCount)) {
    return;
  }
  CDC& dc = *CDC::FromHandle(item->hDC);
  const CRect row(item->rcItem);
  const bool selected = (item->itemState & ODS_SELECTED) != 0;
  dc.FillSolidRect(&row, GetSysColor(selected ? COLOR_HIGHLIGHT : COLOR_WINDOW));
  const CRect sample(row.left + 2, row.top + 1, row.left + 30, row.bottom - 1);
  dc.FillSolidRect(&sample, to_colorref(colors_[item->itemID]));
  dc.SetTextColor(GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
  dc.SetBkMode(TRANSPARENT);
  dc.TextOut(sample.right + 6, row.top, tr(kColorNames[item->itemID]));
  if ((item->itemState & ODS_FOCUS) != 0) {
    dc.DrawFocusRect(&row);
  }
}

void ColorsDialog::OnChangeColor() {
  const int index = list().GetCurSel();
  if (index == LB_ERR) {
    return;
  }
  CColorDialog dialog(to_colorref(colors_[index]), CC_FULLOPEN, this);
  if (dialog.DoModal() == IDOK) {
    const COLORREF color = dialog.GetColor();
    colors_[index] = static_cast<std::uint32_t>(GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color));
    list().Invalidate();
  }
}

void ColorsDialog::OnDefaults() {
  colors_ = Appearance::default_colors();
  list().Invalidate();
}

void ColorsDialog::OnHighContrast() {
  colors_ = high_contrast_colors(Appearance::default_colors(), 0x000000, 0xffffff);
  list().Invalidate();
}

void ColorsDialog::OnOK() {
  profile_.appearance.colors = colors_;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// CursorDialog

CursorDialog::CursorDialog(Profile& profile, CWnd* parent) : ProfileDialog(IDD_CURSOR, profile, parent) {}

BOOL CursorDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const Appearance& look = profile_.appearance;
  CheckRadioButton(IDC_UNDERLINE, IDC_BLOCK, IDC_UNDERLINE + static_cast<int>(look.cursor));
  CheckDlgButton(IDC_BLINK, look.cursor_blink);
  CheckDlgButton(IDC_SOUND, look.sound);
  const TCHAR* names[] = {N_("None"), N_("Horizontal"), N_("Vertical"), N_("Horizontal and vertical")};
  for (int i = 0; i < 4; ++i) {
    add_item(IDC_RULE_LINES, tr(names[i]), i);
  }
  select_data(IDC_RULE_LINES, static_cast<int>(look.rule_lines));
  return TRUE;
}

void CursorDialog::OnOK() {
  Appearance& look = profile_.appearance;
  look.cursor = static_cast<CursorShape>(GetCheckedRadioButton(IDC_UNDERLINE, IDC_BLOCK) - IDC_UNDERLINE);
  look.cursor_blink = IsDlgButtonChecked(IDC_BLINK) != 0;
  look.sound = IsDlgButtonChecked(IDC_SOUND) != 0;
  look.rule_lines = static_cast<RuleLines>(selected_data(IDC_RULE_LINES));
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// EditOptionsDialog

namespace {

/// A check box and its value in the settings.
struct EditOption {
  int id;
  bool& value;
};

/// Return the check boxes of the edit options.
/// @param edit  The settings that the boxes show or change.
std::array<EditOption, 8> edit_options(EditSettings& edit) {
  return {{{IDC_ONLY_MARKED, edit.only_marked}, {IDC_KEEP_MARK, edit.keep_mark}, {IDC_AUTO_COPY, edit.auto_copy},
           {IDC_SPLIT_TABLE, edit.table.split}, {IDC_SKIP_RULES, edit.table.skip_rules},
           {IDC_NUMBERS, edit.table.numbers}, {IDC_PASTE_WRAP, edit.paste.wrap},
           {IDC_PASTE_STOP, edit.paste.stop_at_protected}}};
}

}  // namespace

BEGIN_MESSAGE_MAP(EditOptionsDialog, CDialog)
  ON_BN_CLICKED(IDC_SPLIT_TABLE, OnChange)
  ON_BN_CLICKED(IDC_PASTE_ROWS, OnChange)
  ON_BN_CLICKED(IDC_PASTE_FIELDS, OnChange)
END_MESSAGE_MAP()

EditOptionsDialog::EditOptionsDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_EDIT_OPTIONS, profile, parent) {}

BOOL EditOptionsDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  for (const EditOption& option : edit_options(profile_.edit)) {
    CheckDlgButton(option.id, option.value);
  }
  CheckRadioButton(IDC_PASTE_ROWS, IDC_PASTE_FIELDS, IDC_PASTE_ROWS + static_cast<int>(profile_.edit.paste.flow));
  OnChange();
  return TRUE;
}

/// Make the options grey that have no function with the other ones.
void EditOptionsDialog::OnChange() {
  const auto enable = [this](int id, int needed) { GetDlgItem(id)->EnableWindow(IsDlgButtonChecked(needed) != 0); };
  enable(IDC_SKIP_RULES, IDC_SPLIT_TABLE);
  enable(IDC_NUMBERS, IDC_SPLIT_TABLE);
  enable(IDC_PASTE_WRAP, IDC_PASTE_ROWS);
  enable(IDC_PASTE_STOP, IDC_PASTE_ROWS);
}

void EditOptionsDialog::OnOK() {
  for (const EditOption& option : edit_options(profile_.edit)) {
    option.value = IsDlgButtonChecked(option.id) != 0;
  }
  profile_.edit.paste.flow = static_cast<PasteRules::Flow>(GetCheckedRadioButton(IDC_PASTE_ROWS, IDC_PASTE_FIELDS) -
                                                           IDC_PASTE_ROWS);
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// TraceDialog

BEGIN_MESSAGE_MAP(TraceDialog, CDialog)
  ON_WM_TIMER()
  ON_BN_CLICKED(IDC_TRACE_ON, OnRecord)
  ON_BN_CLICKED(IDC_TRACE_SAVE, OnSave)
END_MESSAGE_MAP()

CEdit& TextDialog::prepare_text(int id) {
  font_.CreateFont(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                   CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, _T("Courier New"));
  auto& text = *static_cast<CEdit*>(GetDlgItem(id));
  text.SetFont(&font_);
  text.SetLimitText(0);  // The largest size that Windows permits.
  return text;
}

TraceDialog::TraceDialog(Trace& trace, const CodePage* codepage, CWnd* parent)
    : TextDialog(IDD_TRACE, parent), trace_(trace), codepage_(codepage) {}

BOOL TraceDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  prepare_text(IDC_TRACE_TEXT);
  CheckDlgButton(IDC_TRACE_ON, trace_.enabled());
  show_new();
  SetTimer(1, 250, nullptr);
  GetDlgItem(IDC_TRACE_ON)->SetFocus();
  return FALSE;  // The function set the focus itself.
}

/// Return entries of the trace as text.
/// @param first  The number of the first entry, counted from the start of
///               the trace.
std::string TraceDialog::format(std::size_t first) const {
  const auto& entries = trace_.entries();
  const std::size_t removed = trace_.total() - entries.size();
  std::string out;
  for (std::size_t i = first > removed ? first - removed : 0; i < entries.size(); ++i) {
    out += Trace::format(entries[i], codepage_);
  }
  std::string lines;
  for (const char c : out) {
    lines += c == '\n' ? "\r\n" : std::string(1, c);
  }
  return lines;
}

/// Add the new entries to the end of the text.
void TraceDialog::show_new() {
  // An edit control on Windows 95 has up to 64 KB of text.
  constexpr int kMaxText = 60000;
  auto& edit = *static_cast<CEdit*>(GetDlgItem(IDC_TRACE_TEXT));
  if (trace_.total() == shown_) {
    return;
  }
  if (trace_.total() < shown_) {
    edit.SetWindowText(_T(""));
    shown_ = 0;
  }
  CString text = to_window(format(shown_));
  shown_ = trace_.total();
  text = text.Right(kMaxText);
  if (edit.GetWindowTextLength() + text.GetLength() > kMaxText) {
    edit.SetWindowText(_T(""));
  }
  const int end = edit.GetWindowTextLength();
  edit.SetSel(end, end);
  edit.ReplaceSel(text);
}

void TraceDialog::OnTimer(UINT_PTR) { show_new(); }

void TraceDialog::OnRecord() { trace_.enable(IsDlgButtonChecked(IDC_TRACE_ON) != 0); }

void TraceDialog::OnSave() {
  CFileDialog dialog(FALSE, _T("txt"), _T("trace.txt"), OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
                     tr("Text files (*.txt)|*.txt|All files (*.*)|*.*||"), this);
  if (dialog.DoModal() == IDOK && !write_file(dialog.GetPathName(), format(0))) {
    MessageBox(tr("The program cannot write the file."), tr("Trace"), MB_ICONEXCLAMATION);
  }
}

// ---------------------------------------------------------------------------
// ClipboardDialog

ClipboardDialog::ClipboardDialog(CWnd* parent) : TextDialog(IDD_CLIPBOARD, parent) {}

BOOL ClipboardDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const std::wstring text = clipboard_text(*this);
  prepare_text(IDC_CLIPBOARD_TEXT)
      .SetWindowText(text.empty() ? CString(tr("The clipboard has no text.")) : CString(text.c_str()));
  GetDlgItem(IDCANCEL)->SetFocus();
  return FALSE;  // The function set the focus itself.
}

// ---------------------------------------------------------------------------
// AboutDialog

// ---------------------------------------------------------------------------
// LanguageDialog

LanguageDialog::LanguageDialog(CWnd* parent) : Dialog(IDD_LANGUAGE, parent) {}

BOOL LanguageDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  CComboBox list;
  list.Attach(GetDlgItem(IDC_LANGUAGE)->m_hWnd);
  const std::string wanted = from_window(AfxGetApp()->GetProfileString(_T("Settings"), _T("Language")));
  const auto add = [&](const std::string& code, const CString& name) {
    codes_.push_back(code);
    const int index = list.AddString(name);
    if (code == wanted) {
      list.SetCurSel(index);
    }
  };
  add("", tr("The language of Windows"));
  list.SetCurSel(0);
  add("en", _T("English"));
  for (const ProgramLanguage& language : program_languages()) {
    if (can_show(language)) {
      add(std::string(language.code), language_name(language));
    }
  }
  list.Detach();
  return TRUE;
}

void LanguageDialog::OnOK() {
  const LRESULT index = SendDlgItemMessage(IDC_LANGUAGE, CB_GETCURSEL);
  AfxGetApp()->WriteProfileString(_T("Settings"), _T("Language"), to_window(codes_[static_cast<std::size_t>(index)]));
  MessageBox(tr("The program uses the language after the next start."), tr("Language"), MB_ICONINFORMATION);
  Dialog::OnOK();
}

// ---------------------------------------------------------------------------
// AboutDialog

AboutDialog::AboutDialog(CWnd* parent) : Dialog(IDD_ABOUT, parent) {}

BOOL AboutDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  SetDlgItemText(IDC_VERSION, _T("OpenPCOMM ") + to_window(version()));
  return TRUE;
}

}  // namespace openpcomm
