// SPDX-License-Identifier: AGPL-3.0-only
#include "transfer_dialogs.h"

#include <afxdlgs.h>

#include <algorithm>
#include <utility>

#include "clipboard.h"
#include "language.h"
#include "openpcomm/utf8.h"
#include "text.h"

namespace openpcomm {

namespace {

const TCHAR* const kListFilter = N_("Transfer lists (*.srl)|*.srl|All files (*.*)|*.*||");

/// Ask for one or more file names.
/// @param open    True to select files that are there.
/// @param name    The name that the dialog shows first.
/// @param folder  The folder that the dialog shows first.
std::vector<std::string> ask_for_names(bool open, const CString& name, const CString& folder, CWnd* parent) {
  constexpr DWORD kSize = 32768;  // Windows needs space for the names of all files.
  CFileDialog dialog(open, nullptr, name, OFN_HIDEREADONLY | (open ? OFN_FILEMUSTEXIST | OFN_ALLOWMULTISELECT : 0),
                     tr("All files (*.*)|*.*||"), parent);
  std::vector<TCHAR> buffer(kSize);
  std::copy_n(static_cast<LPCTSTR>(name), name.GetLength(), buffer.begin());
  dialog.m_ofn.lpstrFile = buffer.data();
  dialog.m_ofn.nMaxFile = kSize;
  dialog.m_ofn.lpstrInitialDir = folder;
  std::vector<std::string> names;
  if (dialog.DoModal() == IDOK) {
    if (!open) {
      return {from_window(dialog.GetPathName())};
    }
    for (POSITION position = dialog.GetStartPosition(); position != nullptr;) {
      names.push_back(from_window(dialog.GetNextPathName(position)));
    }
  }
  return names;
}

}  // namespace

CString file_name_of(const CString& path) {
  return path.Mid(std::max(path.ReverseFind(_T('\\')), path.ReverseFind(_T('/'))) + 1);
}

std::vector<std::string> ask_for_files(const CString& folder, CWnd* parent) {
  return ask_for_names(true, {}, folder, parent);
}

// ---------------------------------------------------------------------------
// TransferItemsDialog

BEGIN_MESSAGE_MAP(TransferItemsDialog, CDialog)
  ON_LBN_SELCHANGE(IDC_TRANSFER_LIST, OnSelect)
  ON_BN_CLICKED(IDC_TRANSFER_ADD, OnAdd)
  ON_BN_CLICKED(IDC_TRANSFER_UPDATE, OnUpdateItem)
  ON_BN_CLICKED(IDC_TRANSFER_REMOVE, OnRemove)
END_MESSAGE_MAP()

BOOL TransferItemsDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  int index = 0;
  for (const TransferType& type : profile_.transfer.types) {
    add_item(IDC_TRANSFER_TYPE, to_window(type.name), index++);
  }
  select_data(IDC_TRANSFER_TYPE, 0);
  int stops[] = {100, 200};  // In dialog units.
  list().SetTabStops(static_cast<int>(std::size(stops)), stops);
  show_items(-1);
  return TRUE;
}

void TransferItemsDialog::show_items(int selected) {
  list().ResetContent();
  for (const TransferItem& item : items_) {
    list().AddString(file_name_of(to_window(item.local)) + _T("\t") + to_window(item.host) + _T("\t") + to_window(item.type));
  }
  list().SetCurSel(selected);
  for (const int id : {IDC_TRANSFER_UPDATE, IDC_TRANSFER_REMOVE}) {
    GetDlgItem(id)->EnableWindow(selected >= 0);
  }
}

TransferItem TransferItemsDialog::current() {
  CString type;
  GetDlgItemText(IDC_TRANSFER_TYPE, type);
  return {from_window(trimmed_text(IDC_TRANSFER_LOCAL)), from_window(trimmed_text(IDC_TRANSFER_HOST)), from_window(type)};
}

void TransferItemsDialog::show(const TransferItem& item) {
  SetDlgItemText(IDC_TRANSFER_LOCAL, to_window(item.local));
  SetDlgItemText(IDC_TRANSFER_HOST, to_window(item.host));
  auto& types = *static_cast<CComboBox*>(GetDlgItem(IDC_TRANSFER_TYPE));
  if (const int index = types.FindStringExact(-1, to_window(item.type)); index != CB_ERR) {
    types.SetCurSel(index);
  }
}

bool TransferItemsDialog::accept(const TransferItem& item) {
  if (!item.local.empty() && !item.host.empty() && item.line().find('|') == item.local.size() &&
      TransferItem::parse(item.line())) {
    return true;
  }
  CString title;
  GetWindowText(title);
  MessageBox(tr("Type the two file names, without the character |."), title, MB_ICONEXCLAMATION);
  GetDlgItem(item.local.empty() ? IDC_TRANSFER_LOCAL : IDC_TRANSFER_HOST)->SetFocus();
  return false;
}

void TransferItemsDialog::OnSelect() {
  const int index = list().GetCurSel();
  if (index != LB_ERR) {
    show(items_[static_cast<std::size_t>(index)]);
  }
  show_items(index);
}

void TransferItemsDialog::OnAdd() {
  if (const TransferItem item = current(); accept(item)) {
    if (items_.size() >= maximum_) {
      MessageBox(tr("The list is full."), tr("Transfer"), MB_ICONEXCLAMATION);
      return;
    }
    // The new item comes after the selected one.
    const int index = list().GetCurSel() == LB_ERR ? static_cast<int>(items_.size()) : list().GetCurSel() + 1;
    items_.insert(items_.begin() + index, item);
    show_items(index);
  }
}

void TransferItemsDialog::OnUpdateItem() {
  const int index = list().GetCurSel();
  if (const TransferItem item = current(); index != LB_ERR && accept(item)) {
    items_[static_cast<std::size_t>(index)] = item;
    show_items(index);
  }
}

void TransferItemsDialog::OnRemove() {
  if (const int index = list().GetCurSel(); index != LB_ERR) {
    items_.erase(items_.begin() + index);
    show_items(std::min(index, static_cast<int>(items_.size()) - 1));
  }
}

// ---------------------------------------------------------------------------
// TransferDialog

BEGIN_MESSAGE_MAP(TransferDialog, TransferItemsDialog)
  ON_BN_CLICKED(IDC_TRANSFER_BROWSE, OnBrowse)
  ON_BN_CLICKED(IDC_TRANSFER_PASTE, OnPasteNames)
  ON_BN_CLICKED(IDC_TRANSFER_TEMPLATES, OnTemplates)
  ON_BN_CLICKED(IDC_TRANSFER_OPEN_LIST, OnOpenList)
  ON_BN_CLICKED(IDC_TRANSFER_SAVE_LIST, OnSaveList)
  ON_EN_KILLFOCUS(IDC_TRANSFER_LOCAL, OnFirstName)
  ON_EN_KILLFOCUS(IDC_TRANSFER_HOST, OnFirstName)
END_MESSAGE_MAP()

TransferDialog::TransferDialog(Profile& profile, bool send, CString folder, CWnd* parent)
    : TransferItemsDialog(send ? IDD_TRANSFER_SEND : IDD_TRANSFER_RECEIVE, profile, parent), send_(send),
      folder_(std::move(folder)) {}

/// Make the second name from the first one. A name that the user typed
/// stays.
void TransferDialog::OnFirstName() {
  const TransferItem item = current();
  const std::string& first = send_ ? item.local : item.host;
  const std::string& second = send_ ? item.host : item.local;
  const std::string& made = send_ ? made_.host : made_.local;
  if (!first.empty() && first != (send_ ? made_.local : made_.host) && (second.empty() || second == made)) {
    made_ = profile_.transfer.complete(send_, first);
    show(made_);
  }
}

/// Add files to the list, or show the name of only one file.
void TransferDialog::add_all(const std::vector<std::string>& names) {
  if (names.size() == 1) {
    made_ = profile_.transfer.complete(send_, names[0]);
    show(made_);
    return;
  }
  for (const std::string& name : names) {
    items_.push_back(profile_.transfer.complete(send_, name));
  }
  show_items(static_cast<int>(items_.size()) - 1);
}

void TransferDialog::OnBrowse() {
  const std::vector<std::string> names =
      ask_for_names(send_, send_ ? CString() : file_name_of(to_window(current().local)), folder_, this);
  if (send_) {
    add_all(names);
  } else if (!names.empty()) {
    SetDlgItemText(IDC_TRANSFER_LOCAL, to_window(names[0]));
  }
}

/// Use each line of the clipboard as the name of a host file.
void TransferDialog::OnPasteNames() {
  std::vector<std::string> names;
  CString text = utf8_to_window(to_utf8(clipboard_text(*this))) + _T("\n");
  for (int end = text.Find(_T('\n')); end >= 0; end = text.Find(_T('\n'))) {
    CString line = text.Left(end);
    line.Trim();
    if (!line.IsEmpty() && line.Find(_T('|')) < 0) {
      names.push_back(from_window(line));
    }
    text = text.Mid(end + 1);
  }
  add_all(names);
}

void TransferDialog::OnTemplates() { TransferTemplatesDialog(profile_, this).DoModal(); }

void TransferDialog::OnOpenList() {
  CFileDialog dialog(TRUE, _T("srl"), nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST, tr(kListFilter), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() != IDOK) {
    return;
  }
  const auto text = read_file(dialog.GetPathName());
  const TransferList list = text ? TransferList::read(IniFile(*text)) : TransferList{};
  if (list.items.empty()) {
    MessageBox(tr("The file has no transfer list."), tr("Open List"), MB_ICONEXCLAMATION);
    return;
  }
  items_ = list.items;
  show_items(0);
  show(items_[0]);
}

void TransferDialog::OnSaveList() {
  if (items_.empty()) {
    MessageBox(tr("Add a file to the list first."), tr("Save List"), MB_ICONEXCLAMATION);
    return;
  }
  CFileDialog dialog(FALSE, _T("srl"), nullptr, OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT, tr(kListFilter), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() == IDOK && !write_file(dialog.GetPathName(), TransferList{items_}.to_file().text())) {
    MessageBox(tr("The program cannot write the file."), tr("Save List"), MB_ICONEXCLAMATION);
  }
}

void TransferDialog::OnOK() {
  if (items_.empty()) {
    OnFirstName();
    const TransferItem item = current();
    if (!accept(item)) {
      return;
    }
    items_.push_back(item);
  }
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// TransferTemplatesDialog

TransferTemplatesDialog::TransferTemplatesDialog(Profile& profile, CWnd* parent)
    : TransferItemsDialog(IDD_TRANSFER_TEMPLATES, profile, parent) {
  items_ = profile.transfer.templates;
  maximum_ = TransferSettings::kMaxTemplates;
}

BOOL TransferTemplatesDialog::OnInitDialog() {
  TransferItemsDialog::OnInitDialog();
  GetDlgItem(IDC_TRANSFER_LOCAL)->SetFocus();
  return FALSE;  // The function set the focus itself.
}

void TransferTemplatesDialog::OnOK() {
  profile_.transfer.templates = items_;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// TransferTypesDialog

namespace {

/// A control for a number of a transfer type. An empty control is 0.
struct TypeNumber {
  int id;
  int IndFileOptions::*value;
  int maximum;
  const TCHAR* name;
};
constexpr TypeNumber kTypeNumbers[] = {{IDC_TYPE_RECORD, &IndFileOptions::record_length, 32767, N_("Record length")},
                                       {IDC_TYPE_BLOCK, &IndFileOptions::block_size, 32767, N_("Block size")},
                                       {IDC_TYPE_PRIMARY, &IndFileOptions::primary, 9999999, N_("Primary space")},
                                       {IDC_TYPE_SECONDARY, &IndFileOptions::secondary, 9999999, N_("Secondary space")},
                                       {IDC_TYPE_AVERAGE, &IndFileOptions::average_block, 65535, N_("Average block")}};

}  // namespace

BEGIN_MESSAGE_MAP(TransferTypesDialog, CDialog)
  ON_LBN_SELCHANGE(IDC_TYPE_LIST, OnSelect)
  ON_BN_CLICKED(IDC_TYPE_KEEP, OnKeep)
  ON_BN_CLICKED(IDC_TYPE_DELETE, OnDelete)
  ON_BN_CLICKED(IDC_TYPE_TEXT, OnOption)
  ON_CBN_SELCHANGE(IDC_TYPE_SPACE, OnOption)
END_MESSAGE_MAP()

TransferTypesDialog::TransferTypesDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_TRANSFER_TYPES, profile, parent), types_(profile.transfer.types) {}

BOOL TransferTypesDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  // The items have the order of the two types in IndFileOptions.
  int index = 0;
  for (const TCHAR* const text :
       {N_("Usual for the host"), N_("Fixed length"), N_("Variable length"), N_("Undefined")}) {
    add_item(IDC_TYPE_FORMAT, tr(text), index++);
  }
  index = 0;
  for (const TCHAR* const text : {N_("Usual for the host"), N_("Tracks"), N_("Cylinders"), N_("Blocks")}) {
    add_item(IDC_TYPE_SPACE, tr(text), index++);
  }
  show_types(0);
  OnSelect();
  return TRUE;
}

/// Fill the list.
void TransferTypesDialog::show_types(int selected) {
  list().ResetContent();
  for (const TransferType& type : types_) {
    list().AddString(to_window(type.name));
  }
  list().SetCurSel(selected);
  GetDlgItem(IDC_TYPE_DELETE)->EnableWindow(types_.size() > 1);
}

/// Show the values of a type.
void TransferTypesDialog::show(const TransferType& type) {
  const IndFileOptions& options = type.options;
  SetDlgItemText(IDC_TYPE_NAME, to_window(type.name));
  CheckDlgButton(IDC_TYPE_TEXT, options.text);
  CheckDlgButton(IDC_TYPE_LINES, options.lines);
  CheckDlgButton(IDC_TYPE_APPEND, options.append);
  select_data(IDC_TYPE_FORMAT, static_cast<int>(options.format));
  select_data(IDC_TYPE_SPACE, static_cast<int>(options.space));
  for (const TypeNumber& item : kTypeNumbers) {
    const int value = options.*item.value;
    SetDlgItemText(item.id, value == 0 ? CString() : to_window(std::to_string(value)));
  }
  SetDlgItemText(IDC_TYPE_OTHER, to_window(options.other));
  OnOption();
}

void TransferTypesDialog::OnSelect() {
  if (const int index = list().GetCurSel(); index != LB_ERR) {
    show(types_[static_cast<std::size_t>(index)]);
  }
}

/// Make the controls grey that have no function with the other options.
void TransferTypesDialog::OnOption() {
  GetDlgItem(IDC_TYPE_LINES)->EnableWindow(IsDlgButtonChecked(IDC_TYPE_TEXT));
  const auto space = static_cast<IndFileOptions::Space>(selected_data(IDC_TYPE_SPACE));
  GetDlgItem(IDC_TYPE_PRIMARY)->EnableWindow(space != IndFileOptions::Space::Default);
  GetDlgItem(IDC_TYPE_SECONDARY)->EnableWindow(space != IndFileOptions::Space::Default);
  GetDlgItem(IDC_TYPE_AVERAGE)->EnableWindow(space == IndFileOptions::Space::Blocks);
}

/// Put the values of the controls into the list. A new name makes a new
/// type.
/// @return False if a value is not correct. Then the user sees a message.
bool TransferTypesDialog::keep() {
  const auto refuse = [this](int id, const CString& text) {
    MessageBox(text, tr("Transfer Types"), MB_ICONEXCLAMATION);
    GetDlgItem(id)->SetFocus();
    return false;
  };
  TransferType type{from_window(trimmed_text(IDC_TYPE_NAME))};
  if (type.name.empty() || type.name.find_first_of(";|") != std::string::npos) {
    return refuse(IDC_TYPE_NAME, tr("Type a name without the characters ; and |."));
  }
  IndFileOptions& options = type.options;
  options.text = IsDlgButtonChecked(IDC_TYPE_TEXT) != 0;
  options.lines = options.text && IsDlgButtonChecked(IDC_TYPE_LINES) != 0;
  options.append = IsDlgButtonChecked(IDC_TYPE_APPEND) != 0;
  options.format = static_cast<IndFileOptions::RecordFormat>(selected_data(IDC_TYPE_FORMAT));
  options.space = static_cast<IndFileOptions::Space>(selected_data(IDC_TYPE_SPACE));
  options.other = from_window(trimmed_text(IDC_TYPE_OTHER));
  for (const TypeNumber& item : kTypeNumbers) {
    const int value = static_cast<int>(GetDlgItemInt(item.id, nullptr, FALSE));
    if (value < 0 || value > item.maximum) {
      CString text;
      text = tr("%1: the largest number is %2.", tr(item.name), item.maximum);
      return refuse(item.id, text);
    }
    options.*item.value = value;
  }
  auto place = std::ranges::find(types_, type.name, &TransferType::name);
  if (place != types_.end()) {
    *place = type;
  } else if (types_.size() < TransferSettings::kMaxTypes) {
    place = types_.insert(types_.end(), type);
  } else {
    return refuse(IDC_TYPE_NAME, tr("The list is full."));
  }
  show_types(static_cast<int>(place - types_.begin()));
  return true;
}

void TransferTypesDialog::OnKeep() { keep(); }

void TransferTypesDialog::OnDelete() {
  if (const int index = list().GetCurSel(); index != LB_ERR && types_.size() > 1) {
    types_.erase(types_.begin() + index);
    show_types(std::min(index, static_cast<int>(types_.size()) - 1));
    OnSelect();
  }
}

void TransferTypesDialog::OnOK() {
  if (keep()) {
    profile_.transfer.types = types_;
    CDialog::OnOK();
  }
}

// ---------------------------------------------------------------------------
// TransferSettingsDialog

TransferSettingsDialog::TransferSettingsDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_TRANSFER_SETTINGS, profile, parent) {}

BOOL TransferSettingsDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const TransferSettings& settings = profile_.transfer;
  int index = 0;
  for (const TCHAR* const text : {_T("MVS/TSO"), _T("VM/CMS"), _T("CICS")}) {
    add_item(IDC_TRANSFER_SYSTEM, text, index++);
  }
  index = 0;
  for (const TCHAR* const text : {N_("Only for VM/CMS and CICS"), N_("Always"), N_("Never")}) {
    add_item(IDC_TRANSFER_CLEAR, tr(text), index++);
  }
  select_data(IDC_TRANSFER_SYSTEM, static_cast<int>(settings.host));
  select_data(IDC_TRANSFER_CLEAR, static_cast<int>(settings.clear));
  SetDlgItemText(IDC_TRANSFER_PROGRAM, to_window(settings.program));
  SetDlgItemText(IDC_TRANSFER_PLACE, to_window(settings.place));
  SetDlgItemText(IDC_TRANSFER_FOLDER, to_window(settings.folder));
  SetDlgItemInt(IDC_TRANSFER_PACKET, settings.packet_size, FALSE);
  SetDlgItemInt(IDC_TRANSFER_TIMEOUT, settings.timeout, FALSE);
  SetDlgItemInt(IDC_TRANSFER_PAUSE, settings.pause, FALSE);
  return TRUE;
}

void TransferSettingsDialog::OnOK() {
  /// A number with its limits.
  struct Number {
    int id;
    int TransferSettings::*value;
    int low, high;
    const TCHAR* name;
  };
  constexpr Number kNumbers[] = {
      {IDC_TRANSFER_PACKET, &TransferSettings::packet_size, IndFileTransfer::kSmallestPacket,
       IndFileTransfer::kLargestPacket, N_("Packet size")},
      {IDC_TRANSFER_TIMEOUT, &TransferSettings::timeout, 0, 65535, N_("Time without an answer")},
      {IDC_TRANSFER_PAUSE, &TransferSettings::pause, 0, 60000, N_("Pause")}};
  TransferSettings settings = profile_.transfer;
  for (const Number& item : kNumbers) {
    const int value = static_cast<int>(GetDlgItemInt(item.id, nullptr, FALSE));
    if (value < item.low || value > item.high) {
      CString text;
      text = tr("%1: type a number from %2 to %3.", tr(item.name), item.low, item.high);
      MessageBox(text, tr("Transfer Settings"), MB_ICONEXCLAMATION);
      GetDlgItem(item.id)->SetFocus();
      return;
    }
    settings.*item.value = value;
  }
  settings.host = static_cast<IndFileOptions::Host>(selected_data(IDC_TRANSFER_SYSTEM));
  settings.clear = static_cast<TransferSettings::Clear>(selected_data(IDC_TRANSFER_CLEAR));
  settings.program = from_window(trimmed_text(IDC_TRANSFER_PROGRAM));
  if (settings.program.empty()) {
    settings.program = TransferSettings{}.program;
  }
  settings.place = from_window(trimmed_text(IDC_TRANSFER_PLACE));
  settings.folder = from_window(trimmed_text(IDC_TRANSFER_FOLDER));
  profile_.transfer = settings;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// TranslationDialog

BEGIN_MESSAGE_MAP(TranslationDialog, CDialog)
  ON_BN_CLICKED(IDC_TABLE_ADD, OnAdd)
  ON_BN_CLICKED(IDC_TABLE_REMOVE, OnRemove)
END_MESSAGE_MAP()

TranslationDialog::TranslationDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_TRANSLATION, profile, parent), changes_(profile.transfer.changes) {}

BOOL TranslationDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  for (const int number : PcCodePage::numbers()) {
    add_item(IDC_TABLE_PAGE, number == PcCodePage::kUtf8 ? CString(_T("UTF-8")) : to_window(std::to_string(number)), number);
  }
  select_data(IDC_TABLE_PAGE, profile_.transfer.local_page);
  show_changes();
  return TRUE;
}

/// Fill the list of the changes.
void TranslationDialog::show_changes() {
  list().ResetContent();
  for (const auto& change : changes_) {
    std::string character;
    append_utf8(character, change.first);
    CString line;
    line.Format(_T("%s\tU+%04X\tX'%02X'"), static_cast<LPCTSTR>(utf8_to_window(character)),
                static_cast<unsigned>(change.first), change.second);
    list().AddString(line);
  }
}

void TranslationDialog::OnAdd() {
  const std::string text = window_to_utf8(trimmed_text(IDC_TABLE_CHARACTER));
  const std::string code = from_window(trimmed_text(IDC_TABLE_CODE));
  // A character as a number has the form of a change, without the "U+".
  std::string number;
  if (text.size() > 2 && (text[0] == 'U' || text[0] == 'u') && text[1] == '+') {
    number = text.substr(2);
  } else if (std::string_view rest = text; !rest.empty()) {
    number = to_text({{take_utf8(rest), std::uint8_t{0}}});
    number.resize(rest.empty() ? number.find(':') : 0);
  }
  const auto change = parse_changes(number + ":" + code);
  if (!change || change->size() != 1) {
    MessageBox(tr("Type one character, and its host code as two hexadecimal digits."), tr("Translation Table"),
               MB_ICONEXCLAMATION);
    return;
  }
  std::erase_if(changes_, [&](const auto& old) { return old.first == change->front().first; });
  changes_.push_back(change->front());
  show_changes();
}

void TranslationDialog::OnRemove() {
  if (const int index = list().GetCurSel(); index != LB_ERR) {
    changes_.erase(changes_.begin() + index);
    show_changes();
  }
}

void TranslationDialog::OnOK() {
  profile_.transfer.local_page = selected_data(IDC_TABLE_PAGE);
  profile_.transfer.changes = changes_;
  CDialog::OnOK();
}

}  // namespace openpcomm
