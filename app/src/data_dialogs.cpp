// SPDX-License-Identifier: AGPL-3.0-only
#include "data_dialogs.h"

#include "language.h"

#include <afxdlgs.h>

#include <charconv>
#include <iterator>
#include <utility>

#include "openpcomm/drda_data.h"
#include "text.h"

namespace openpcomm {

namespace {

const TCHAR* const kRequestFilter = N_("Data requests (*.opr)|*.opr|All files (*.*)|*.*||");

/// The types of files, with the extension that each one has.
struct FormatName {
  TableFormat format;
  const TCHAR* name;
  const TCHAR* extension;
};
constexpr FormatName kFormats[] = {
    {TableFormat::Csv, N_("CSV, for spreadsheets"), _T(".csv")},
    {TableFormat::Xlsx, N_("Excel workbook"), _T(".xlsx")},
    {TableFormat::Tab, N_("Text with tabs"), _T(".txt")},
    {TableFormat::Fixed, N_("Text with fixed columns"), _T(".txt")},
    {TableFormat::Dif, _T("DIF"), _T(".dif")},
};

/// Return the extension for a type of file.
CString extension_of(TableFormat format) {
  for (const FormatName& item : kFormats) {
    if (item.format == format) {
      return item.extension;
    }
  }
  return {};
}

}  // namespace

// ---------------------------------------------------------------------------
// DataDialog

BEGIN_MESSAGE_MAP(DataDialog, CDialog)
  ON_BN_CLICKED(IDC_DATA_SECURE, OnSecure)
  ON_BN_CLICKED(IDC_DATA_BROWSE, OnBrowse)
  ON_BN_CLICKED(IDC_DATA_OWN_SQL, OnChange)
  ON_BN_CLICKED(IDC_DATA_OPEN, OnOpenRequest)
  ON_BN_CLICKED(IDC_DATA_SAVE, OnSaveRequest)
  ON_CBN_SELCHANGE(IDC_DATA_FORMAT, OnFormat)
END_MESSAGE_MAP()

BOOL DataDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  for (const FormatName& item : kFormats) {
    if (!sends() || item.format != TableFormat::Xlsx) {
      add_item(IDC_DATA_FORMAT, tr(item.name), static_cast<int>(item.format));
    }
  }
  for (const int page : PcCodePage::numbers()) {
    add_item(IDC_DATA_PAGE, page == PcCodePage::kUtf8 ? CString(_T("UTF-8")) : to_window(std::to_string(page)), page);
  }
  for (const char separator : {',', ';', '|'}) {
    add_item(IDC_DATA_SEPARATOR, CString(static_cast<TCHAR>(separator)), separator);
  }
  for (const char decimal : {'.', ','}) {
    add_item(IDC_DATA_DECIMAL, CString(static_cast<TCHAR>(decimal)), decimal);
  }
  show();
  return TRUE;
}

void DataDialog::show_text(int id, const std::string& text) { SetDlgItemText(id, utf8_to_window(text)); }
std::string DataDialog::text(int id) { return window_to_utf8(trimmed_text(id)); }

int DataDialog::number(int id) {
  const std::string digits = text(id);
  int value = -1;
  const auto end = std::from_chars(digits.data(), digits.data() + digits.size(), value);
  return end.ec == std::errc() && end.ptr == digits.data() + digits.size() ? value : -1;
}

void DataDialog::show() {
  show_text(IDC_DATA_HOST, request_.host);
  show_text(IDC_DATA_DATABASE, request_.database);
  show_text(IDC_DATA_USER, request_.user);
  show_text(IDC_DATA_TABLE, request_.table);
  SetDlgItemInt(IDC_DATA_PORT, request_.port, FALSE);
  CheckDlgButton(IDC_DATA_SECURE, request_.secure);
  SetDlgItemText(IDC_DATA_FILE, to_window(request_.file));
  select_data(IDC_DATA_FORMAT, static_cast<int>(request_.format.format));
  select_data(IDC_DATA_PAGE, request_.format.code_page);
  select_data(IDC_DATA_SEPARATOR, request_.format.separator);
  select_data(IDC_DATA_DECIMAL, request_.format.decimal);
  CheckDlgButton(IDC_DATA_NAMES, request_.format.header);
  OnChange();
}

void DataDialog::read() {
  const std::string host = text(IDC_DATA_HOST);
  if (host != request_.host) {
    request_.trusted_certificate.clear();  // The user trusted the certificate of a different host.
  }
  request_.host = host;
  request_.database = text(IDC_DATA_DATABASE);
  request_.user = text(IDC_DATA_USER);
  request_.table = text(IDC_DATA_TABLE);
  request_.port = number(IDC_DATA_PORT);
  request_.secure = IsDlgButtonChecked(IDC_DATA_SECURE) != 0;
  request_.file = from_window(trimmed_text(IDC_DATA_FILE));
  request_.format.format = static_cast<TableFormat>(selected_data(IDC_DATA_FORMAT));
  request_.format.code_page = selected_data(IDC_DATA_PAGE);
  request_.format.separator = static_cast<char>(selected_data(IDC_DATA_SEPARATOR));
  request_.format.decimal = static_cast<char>(selected_data(IDC_DATA_DECIMAL));
  request_.format.header = IsDlgButtonChecked(IDC_DATA_NAMES) != 0;
}

void DataDialog::OnChange() {
  const auto format = static_cast<TableFormat>(selected_data(IDC_DATA_FORMAT));
  const bool is_text = format != TableFormat::Xlsx;
  GetDlgItem(IDC_DATA_PAGE)->EnableWindow(is_text);
  GetDlgItem(IDC_DATA_DECIMAL)->EnableWindow(is_text && format != TableFormat::Dif);
  GetDlgItem(IDC_DATA_SEPARATOR)->EnableWindow(format == TableFormat::Csv);
}

/// Use the usual port for the security, if the user did not select one.
void DataDialog::OnSecure() {
  const bool secure = IsDlgButtonChecked(IDC_DATA_SECURE) != 0;
  if (number(IDC_DATA_PORT) == (secure ? DataRequest::kPort : DataRequest::kSecurePort)) {
    SetDlgItemInt(IDC_DATA_PORT, secure ? DataRequest::kSecurePort : DataRequest::kPort, FALSE);
  }
}

/// Use the extension of the type for a file to write.
void DataDialog::OnFormat() {
  OnChange();
  CString file = trimmed_text(IDC_DATA_FILE);
  const int point = file.ReverseFind(_T('.'));
  if (sends() || point <= file.ReverseFind(kPathSeparator)) {
    return;
  }
  for (const FormatName& item : kFormats) {
    if (file.Mid(point).CompareNoCase(item.extension) == 0) {
      SetDlgItemText(IDC_DATA_FILE, file.Left(point) + extension_of(static_cast<TableFormat>(selected_data(IDC_DATA_FORMAT))));
      return;
    }
  }
}

void DataDialog::OnBrowse() {
  CString filter = tr("All files (*.*)|*.*||");
  const CString extension = extension_of(static_cast<TableFormat>(selected_data(IDC_DATA_FORMAT)));
  filter = _T("*") + extension + _T("|*") + extension + _T("|") + filter;
  CFileDialog dialog(sends(), extension.Mid(1), nullptr, OFN_HIDEREADONLY | (sends() ? OFN_FILEMUSTEXIST : 0), filter, this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() == IDOK) {
    SetDlgItemText(IDC_DATA_FILE, dialog.GetPathName());
  }
}

void DataDialog::OnOpenRequest() {
  CFileDialog dialog(TRUE, _T("opr"), nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST, tr(kRequestFilter), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() != IDOK) {
    return;
  }
  const auto content = read_file(dialog.GetPathName());
  DataRequest request;
  if (content) {
    request.read(IniFile(*content));
  }
  if (request.host.empty()) {
    MessageBox(tr("The file has no data request."), tr("Open Request"), MB_ICONEXCLAMATION);
    return;
  }
  request_ = request;
  show();
}

void DataDialog::OnSaveRequest() {
  read();
  if (const auto [id, message] = problem(); id != 0) {
    MessageBox(message, tr("Save Request"), MB_ICONEXCLAMATION);
    GetDlgItem(id)->SetFocus();
    return;
  }
  CFileDialog dialog(FALSE, _T("opr"), nullptr, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, tr(kRequestFilter), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() != IDOK) {
    return;
  }
  IniFile out;
  request_.write(out);
  if (!write_file(dialog.GetPathName(), out.text())) {
    MessageBox(tr("The program cannot write the file."), tr("Save Request"), MB_ICONEXCLAMATION);
  }
}

std::pair<int, CString> DataDialog::problem() {
  if (request_.host.empty()) {
    return {IDC_DATA_HOST, tr("Type the name or the address of the host.")};
  }
  if (request_.port < 1 || request_.port > 65535) {
    return {IDC_DATA_PORT, tr("The port must be a number from 1 to 65535.")};
  }
  if (request_.database.empty()) {
    return {IDC_DATA_DATABASE, tr("Type the name of the database. On the host, the command WRKRDBDIRE shows it: "
                               "it is the entry with the location *LOCAL. Usually it is the name of the system.")};
  }
  if (request_.user.empty()) {
    return {IDC_DATA_USER, tr("Type your user ID.")};
  }
  if (request_.sql.empty() && TableName::parse(request_.table).table.empty()) {
    return {IDC_DATA_TABLE, tr("Type the name of the table, for example MYLIB/CUSTOMERS.")};
  }
  if (request_.file.empty()) {
    return {IDC_DATA_FILE, tr("Select a file on this computer.")};
  }
  return {0, {}};
}

void DataDialog::OnOK() {
  read();
  CString title;
  GetWindowText(title);
  if (const auto [id, message] = problem(); id != 0) {
    MessageBox(message, title, MB_ICONEXCLAMATION);
    GetDlgItem(id)->SetFocus();
    return;
  }
  if (!request_.secure &&
      MessageBox(tr("Without TLS, other computers on the network can read your password and the data. Continue?"),
                 title, MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) {
    return;
  }
  EndDialog(IDOK);
}

// ---------------------------------------------------------------------------
// SendDataDialog

BOOL SendDataDialog::OnInitDialog() {
  add_item(IDC_DATA_ACTION, tr("Add the rows to the table"), static_cast<int>(TableAction::Add));
  add_item(IDC_DATA_ACTION, tr("Replace all rows of the table"), static_cast<int>(TableAction::Replace));
  add_item(IDC_DATA_ACTION, tr("Make a new table from the file"), static_cast<int>(TableAction::Create));
  return DataDialog::OnInitDialog();
}

void SendDataDialog::show() {
  DataDialog::show();
  select_data(IDC_DATA_ACTION, static_cast<int>(request_.action));
}

void SendDataDialog::read() {
  DataDialog::read();
  request_.action = static_cast<TableAction>(selected_data(IDC_DATA_ACTION));
  request_.sql.clear();
}

void SendDataDialog::OnOK() {
  read();
  if (problem().first == 0 && request_.action == TableAction::Replace &&
      MessageBox(tr("The program deletes all rows of %1 before it sends the file. You cannot undo this. Continue?",
                    utf8_to_window(request_.table)),
                 tr("Send Data To IBM i"), MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) {
    return;
  }
  DataDialog::OnOK();
}

// ---------------------------------------------------------------------------
// ReceiveDataDialog

void ReceiveDataDialog::show() {
  show_text(IDC_DATA_COLUMNS, request_.columns);
  show_text(IDC_DATA_WHERE, request_.where);
  show_text(IDC_DATA_ORDER, request_.order);
  show_text(IDC_DATA_SQL, request_.sql);
  SetDlgItemInt(IDC_DATA_MOST, request_.most_rows, FALSE);
  SetDlgItemInt(IDC_DATA_CCSID, request_.binary_ccsid, FALSE);
  CheckDlgButton(IDC_DATA_OWN_SQL, !request_.sql.empty());
  DataDialog::show();
}

void ReceiveDataDialog::read() {
  DataDialog::read();
  request_.columns = text(IDC_DATA_COLUMNS);
  request_.where = text(IDC_DATA_WHERE);
  request_.order = text(IDC_DATA_ORDER);
  request_.most_rows = number(IDC_DATA_MOST);
  request_.binary_ccsid = number(IDC_DATA_CCSID);
  request_.sql = IsDlgButtonChecked(IDC_DATA_OWN_SQL) ? text(IDC_DATA_SQL) : "";
}

std::pair<int, CString> ReceiveDataDialog::problem() {
  if (IsDlgButtonChecked(IDC_DATA_OWN_SQL) && request_.sql.empty()) {
    return {IDC_DATA_SQL, tr("Type the SQL statement, for example SELECT * FROM MYLIB.CUSTOMERS.")};
  }
  if (request_.most_rows < 0) {
    return {IDC_DATA_MOST, tr("The largest number of rows must be a number. Zero gives all rows.")};
  }
  if (!CcsidDecoder(request_.binary_ccsid).valid()) {
    return {IDC_DATA_CCSID, tr("The program does not know this CCSID.")};
  }
  return DataDialog::problem();
}

void ReceiveDataDialog::OnChange() {
  DataDialog::OnChange();
  const bool own = IsDlgButtonChecked(IDC_DATA_OWN_SQL) != 0;
  GetDlgItem(IDC_DATA_SQL)->EnableWindow(own);
  for (const int id : {IDC_DATA_TABLE, IDC_DATA_COLUMNS, IDC_DATA_WHERE, IDC_DATA_ORDER, IDC_DATA_MOST}) {
    GetDlgItem(id)->EnableWindow(!own);
  }
}

void ReceiveDataDialog::OnOK() {
  read();
  const CString path = with_folder(to_window(request_.file), folder());
  if (problem().first == 0 && ::GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES &&
      MessageBox(tr("%1 is there already. Replace it?", path), tr("Receive Data From IBM i"),
                 MB_ICONQUESTION | MB_YESNO) != IDYES) {
    return;
  }
  DataDialog::OnOK();
}

}  // namespace openpcomm
