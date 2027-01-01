// SPDX-License-Identifier: AGPL-3.0-only
#include "print_dialogs.h"

#include <afxdlgs.h>

#include "action_file.h"
#include "language.h"
#include "printer.h"
#include "../res/resource.h"
#include "text.h"

namespace openpcomm {

namespace {

/// A control for a number of the page setup. An empty control is the value 0.
struct NumberControl {
  int id;
  int PageSetup::*value;
  int low, high;
  const TCHAR* name;
};

constexpr NumberControl kNumbers[] = {
    {IDC_PAGE_CPI, &PageSetup::characters_per_inch, 1, 40, N_("Characters per inch")},
    {IDC_PAGE_LPI, &PageSetup::lines_per_inch, 1, 40, N_("Lines per inch")},
    {IDC_PAGE_COLUMNS, &PageSetup::columns, 1, 255, N_("Characters per line")},
    {IDC_PAGE_LINES, &PageSetup::lines, 1, 255, N_("Lines per page")}};

// The dialog shows the margins in 1/100 inch, and the settings have 1/1000.
constexpr int kMarginUnits = 10, kMaxMargin = 300;

}  // namespace

// ---------------------------------------------------------------------------
// PrinterSetupDialog

BEGIN_MESSAGE_MAP(PrinterSetupDialog, CDialog)
  ON_BN_CLICKED(IDC_TO_PRINTER, OnTarget)
  ON_BN_CLICKED(IDC_TO_PDF, OnTarget)
  ON_BN_CLICKED(IDC_TO_TEXT, OnTarget)
  ON_BN_CLICKED(IDC_PRINT_BROWSE, OnBrowse)
  ON_BN_CLICKED(IDC_DEFINITION_BROWSE, OnBrowseDefinition)
  ON_EN_CHANGE(IDC_DEFINITION_FILE, OnTarget)
END_MESSAGE_MAP()

PrinterSetupDialog::PrinterSetupDialog(Profile& profile, CString folder, CWnd* parent)
    : ProfileDialog(IDD_PRINTER_SETUP, profile, parent), folder_(std::move(folder)) {}

PrintSettings::Target PrinterSetupDialog::target() const {
  return static_cast<PrintSettings::Target>(
      const_cast<PrinterSetupDialog*>(this)->GetCheckedRadioButton(IDC_TO_PRINTER, IDC_TO_TEXT) - IDC_TO_PRINTER);
}

BOOL PrinterSetupDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  const PrintSettings& print = profile_.print;
  // Item 0 is the default printer. A printer that Windows does not have at
  // this time stays in the list.
  add_item(IDC_PRINTERS, tr("The default printer of Windows"));
  auto& list = *static_cast<CComboBox*>(GetDlgItem(IDC_PRINTERS));
  for (const CString& name : WindowsPrinter::names()) {
    add_item(IDC_PRINTERS, name);
  }
  const CString current = to_window(print.printer);
  if (!current.IsEmpty() && list.FindStringExact(0, current) == CB_ERR) {
    add_item(IDC_PRINTERS, current);
  }
  list.SetCurSel(current.IsEmpty() ? 0 : list.FindStringExact(0, current));
  CheckRadioButton(IDC_TO_PRINTER, IDC_TO_TEXT, IDC_TO_PRINTER + static_cast<int>(print.target));
  CheckDlgButton(IDC_PRINT_ASK, print.ask);
  CheckDlgButton(IDC_PRINT_APPEND, print.append);
  SetDlgItemText(IDC_PRINT_FILE, to_window(print.file));
  SetDlgItemText(IDC_DEFINITION_FILE, to_window(print.definition));
  OnTarget();
  return TRUE;
}

/// Make the controls grey that have no function with the selected output.
void PrinterSetupDialog::OnTarget() {
  const bool printer = target() == PrintSettings::Target::Printer;
  for (const int id : {IDC_PRINTERS, IDC_DEFINITION_FILE, IDC_DEFINITION_BROWSE}) {
    GetDlgItem(id)->EnableWindow(printer);
  }
  // With a definition file, the dialog of Windows has no function.
  GetDlgItem(IDC_PRINT_ASK)->EnableWindow(printer && trimmed_text(IDC_DEFINITION_FILE).IsEmpty());
  for (const int id : {IDC_PRINT_FILE, IDC_PRINT_BROWSE}) {
    GetDlgItem(id)->EnableWindow(!printer);
  }
  GetDlgItem(IDC_PRINT_APPEND)->EnableWindow(target() == PrintSettings::Target::Text);
}

void PrinterSetupDialog::OnBrowse() {
  const CString extension = target() == PrintSettings::Target::Pdf ? _T("pdf") : _T("txt");
  if (const CString path = ask_action_file(false, extension, folder_, CString(), this); !path.IsEmpty()) {
    SetDlgItemText(IDC_PRINT_FILE, path);
  }
}

void PrinterSetupDialog::OnBrowseDefinition() {
  CFileDialog dialog(TRUE, nullptr, nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST,
                     tr("Printer definition files (*.def;*.pdf)|*.def;*.pdf|All files (*.*)|*.*||"), this);
  dialog.m_ofn.lpstrInitialDir = folder_;
  if (dialog.DoModal() == IDOK) {
    SetDlgItemText(IDC_DEFINITION_FILE, dialog.GetPathName());
  }
}

void PrinterSetupDialog::OnOK() {
  PrintSettings& print = profile_.print;
  print.target = target();
  CString name;
  if (const auto& list = *static_cast<CComboBox*>(GetDlgItem(IDC_PRINTERS)); list.GetCurSel() > 0) {
    list.GetLBText(list.GetCurSel(), name);
  }
  print.printer = from_window(name);
  print.ask = IsDlgButtonChecked(IDC_PRINT_ASK) != 0;
  print.file = from_window(trimmed_text(IDC_PRINT_FILE));
  print.definition = from_window(trimmed_text(IDC_DEFINITION_FILE));
  print.append = IsDlgButtonChecked(IDC_PRINT_APPEND) != 0;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// PageSetupDialog

BEGIN_MESSAGE_MAP(PageSetupDialog, CDialog)
  ON_BN_CLICKED(IDC_SETUP_STANDARD, OnStandard)
END_MESSAGE_MAP()

PageSetupDialog::PageSetupDialog(Profile& profile, CWnd* parent) : ProfileDialog(IDD_PAGE_SETUP, profile, parent) {}

BOOL PageSetupDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  show_fonts(profile_.print.page.font);
  int index = 0;
  for (const Paper& paper : Paper::all()) {
    add_item(IDC_PAGE_PAPER, translated(std::string(paper.name)), index++);
  }
  for (int count = 1; count <= PageSetup::kMaxScreens; ++count) {
    add_item(IDC_PAGE_SCREENS, to_window(std::to_string(count)), count);
  }
  show(profile_.print.page);
  return TRUE;
}

/// Show the values of a page setup.
void PageSetupDialog::show(const PageSetup& page) {
  const auto papers = Paper::all();
  for (int i = 0; i < static_cast<int>(papers.size()); ++i) {
    if (papers[static_cast<std::size_t>(i)].size == page.paper) {
      select_data(IDC_PAGE_PAPER, i);
    }
  }
  select_data(IDC_PAGE_SCREENS, page.screens);
  static_cast<CComboBox*>(GetDlgItem(IDC_FACE))->SelectString(-1, to_window(page.font));
  SetDlgItemInt(IDC_PAGE_MARGIN, page.margin / kMarginUnits, FALSE);
  for (const NumberControl& item : kNumbers) {
    const int value = page.*item.value;
    SetDlgItemText(item.id, value == 0 ? CString() : to_window(std::to_string(value)));
  }
  CheckDlgButton(IDC_PAGE_LANDSCAPE, page.landscape);
  CheckDlgButton(IDC_PAGE_SKIP_EMPTY, page.skip_empty);
  CheckDlgButton(IDC_PAGE_COLOR, page.color);
}

void PageSetupDialog::OnOK() {
  PageSetup page;
  const auto refuse = [this](int id, const CString& text) {
    MessageBox(text, tr("Page Setup"), MB_ICONEXCLAMATION);
    GetDlgItem(id)->SetFocus();
  };
  for (const NumberControl& item : kNumbers) {
    if (trimmed_text(item.id).IsEmpty()) {
      continue;
    }
    const int value = static_cast<int>(GetDlgItemInt(item.id, nullptr, FALSE));
    if (value < item.low || value > item.high) {
      CString text;
      text = tr("%1: type a number from %2 to %3. An empty field is automatic.", tr(item.name), item.low, item.high);
      refuse(item.id, text);
      return;
    }
    page.*item.value = value;
  }
  const int margin = static_cast<int>(GetDlgItemInt(IDC_PAGE_MARGIN, nullptr, FALSE));
  if (margin < 0 || margin > kMaxMargin) {
    CString text;
    text = tr("The margins must be from 0 to %1 hundredths of an inch.", kMaxMargin);
    refuse(IDC_PAGE_MARGIN, text);
    return;
  }
  page.margin = margin * kMarginUnits;
  page.paper = Paper::all()[static_cast<std::size_t>(selected_data(IDC_PAGE_PAPER))].size;
  page.screens = selected_data(IDC_PAGE_SCREENS);
  page.font = from_window(trimmed_text(IDC_FACE));
  page.landscape = IsDlgButtonChecked(IDC_PAGE_LANDSCAPE) != 0;
  page.skip_empty = IsDlgButtonChecked(IDC_PAGE_SKIP_EMPTY) != 0;
  page.color = IsDlgButtonChecked(IDC_PAGE_COLOR) != 0;
  profile_.print.page = page;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// PictureSetupDialog

PictureSetupDialog::PictureSetupDialog(Profile& profile, CWnd* parent)
    : ProfileDialog(IDD_PICTURE_SETUP, profile, parent) {}

BOOL PictureSetupDialog::OnInitDialog() {
  Dialog::OnInitDialog();
  add_item(IDC_PICTURE_SIZE, tr("As wide as the paper"), 1);
  for (int divisor = 2; divisor <= PrintSettings::kMaxDivisor; ++divisor) {
    add_item(IDC_PICTURE_SIZE, tr("1/%1 of the width", to_window(std::to_string(divisor))), divisor);
  }
  select_data(IDC_PICTURE_SIZE, profile_.print.divisor);
  CheckDlgButton(IDC_PICTURE_ON_WHITE, profile_.print.on_white);
  return TRUE;
}

void PictureSetupDialog::OnOK() {
  profile_.print.divisor = selected_data(IDC_PICTURE_SIZE);
  profile_.print.on_white = IsDlgButtonChecked(IDC_PICTURE_ON_WHITE) != 0;
  CDialog::OnOK();
}

}  // namespace openpcomm
