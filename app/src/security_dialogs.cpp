// SPDX-License-Identifier: AGPL-3.0-only
#include "security_dialogs.h"

#include <afxdlgs.h>

#include <algorithm>
#include <utility>

#include "text.h"

namespace openpcomm {

namespace {

/// Return a fingerprint with a space after each group of 8 digits.
CString grouped(const std::string& fingerprint) {
  constexpr std::size_t kGroup = 8;
  std::string out;
  for (std::size_t i = 0; i < fingerprint.size(); i += kGroup) {
    out += (i > 0 ? " " : "") + fingerprint.substr(i, kGroup);
  }
  return to_window(out);
}

}  // namespace

// ---------------------------------------------------------------------------
// CertificatesDialog

BEGIN_MESSAGE_MAP(CertificatesDialog, CDialog)
  ON_CBN_SELCHANGE(IDC_CLIENT_CERTIFICATE, OnSelect)
  ON_BN_CLICKED(IDC_CLIENT_BROWSE, OnBrowseClient)
  ON_BN_CLICKED(IDC_ISSUER_BROWSE, OnBrowseIssuer)
  ON_BN_CLICKED(IDC_FORGET, OnForget)
END_MESSAGE_MAP()

CertificatesDialog::CertificatesDialog(TlsSettings& settings, CWnd* parent)
    : CDialog(IDD_CERTIFICATES, parent), settings_(settings), certificates_(client_certificates()),
      trusted_(settings.trusted_certificate) {}

BOOL CertificatesDialog::OnInitDialog() {
  CDialog::OnInitDialog();
  const std::string& current = settings_.client_certificate;
  const std::string file = settings_.client_file();
  // The order is the one of the type Item.
  list().AddString(_T("None"));
  list().AddString(_T("Automatic: Windows finds the correct one"));
  list().AddString(_T("From a file"));
  int selected = current.empty() ? kNone : !file.empty() ? kFile : kAutomatic;
  if (current != "auto" && selected == kAutomatic) {
    // Keep a certificate that is not there now, for example on a smart card.
    if (std::ranges::find(certificates_, current, &ClientCertificate::id) == certificates_.end()) {
      certificates_.push_back({"Not available now: " + current.substr(0, 16), "", "", current});
    }
  }
  for (const ClientCertificate& item : certificates_) {
    const CString until = item.valid_to.empty() ? CString() : _T(" (until ") + to_window(item.valid_to) + _T(")");
    const int index = list().AddString(to_window(item.name) + until);
    if (item.id == current) {
      selected = index;
    }
  }
  list().SetCurSel(selected);
  SetDlgItemText(IDC_CLIENT_FILE, to_window(file));
  SetDlgItemText(IDC_ISSUER_FILE, to_window(settings_.issuer_file));
  CheckDlgButton(IDC_OLD_VERSIONS, settings_.old_versions);
  show_trusted();
  OnSelect();
  return TRUE;
}

/// Show the certificate that the user always trusts.
void CertificatesDialog::show_trusted() {
  SetDlgItemText(IDC_TRUSTED, trusted_.empty() ? CString(_T("None")) : grouped(trusted_));
  GetDlgItem(IDC_FORGET)->EnableWindow(!trusted_.empty());
}

void CertificatesDialog::OnForget() {
  trusted_.clear();
  show_trusted();
}

void CertificatesDialog::OnSelect() {
  const BOOL file = list().GetCurSel() == kFile;
  GetDlgItem(IDC_CLIENT_FILE)->EnableWindow(file);
  GetDlgItem(IDC_CLIENT_BROWSE)->EnableWindow(file);
}

/// Ask for a file.
/// @param id  The number of the edit control for the path.
void CertificatesDialog::browse(int id) {
  CFileDialog dialog(TRUE, _T("pem"), nullptr, OFN_HIDEREADONLY | OFN_FILEMUSTEXIST,
                     _T("Certificates (*.pem;*.crt;*.cer)|*.pem;*.crt;*.cer|All files (*.*)|*.*||"), this);
  if (dialog.DoModal() == IDOK) {
    SetDlgItemText(id, dialog.GetPathName());
  }
}

void CertificatesDialog::OnOK() {
  CString client, issuer;
  GetDlgItemText(IDC_CLIENT_FILE, client);
  GetDlgItemText(IDC_ISSUER_FILE, issuer);
  const int selected = list().GetCurSel();
  if (selected == kFile && client.IsEmpty()) {
    MessageBox(_T("Select the file with your certificate and its private key."), _T("Certificates"),
               MB_ICONEXCLAMATION);
    GetDlgItem(IDC_CLIENT_FILE)->SetFocus();
    return;
  }
  switch (selected) {
    case kNone: settings_.client_certificate.clear(); break;
    case kAutomatic: settings_.client_certificate = "auto"; break;
    case kFile: settings_.client_certificate = "file:" + from_window(client); break;
    default: settings_.client_certificate = certificates_[selected - kFirstCertificate].id; break;
  }
  settings_.issuer_file = from_window(issuer);
  settings_.trusted_certificate = trusted_;
  settings_.old_versions = IsDlgButtonChecked(IDC_OLD_VERSIONS) != 0;
  CDialog::OnOK();
}

// ---------------------------------------------------------------------------
// HostCertificateDialog

HostCertificateDialog::HostCertificateDialog(CString problem, const TlsInfo& info, bool decide, CWnd* parent)
    : CDialog(IDD_HOST_CERTIFICATE, parent), problem_(std::move(problem)), info_(info), decide_(decide) {}

BOOL HostCertificateDialog::OnInitDialog() {
  CDialog::OnInitDialog();
  const CertificateInfo& item = info_.certificate;
  CString details;
  const auto add = [&details](const TCHAR* name, const CString& value) {
    if (!value.IsEmpty()) {
      details += CString(name) + _T(": ") + value + _T("\r\n");
    }
  };
  add(_T("Certificate for"), to_window(item.subject));
  add(_T("Names of the host"), to_window(item.names));
  add(_T("Issuer"), to_window(item.issuer));
  add(_T("Valid from"), to_window(item.valid_from));
  add(_T("Valid to"), to_window(item.valid_to));
  add(_T("SHA-256 fingerprint"), grouped(item.fingerprint));
  add(_T("Protocol"), to_window(info_.protocol));
  add(_T("Cipher"), to_window(info_.cipher));
  add(_T("Library"), to_window(info_.library));
  SetDlgItemText(IDC_PROBLEM, problem_);
  SetDlgItemText(IDC_DETAILS, details);
  if (!decide_) {
    SetWindowText(_T("Security of the Connection"));
    GetDlgItem(IDC_ALWAYS)->ShowWindow(SW_HIDE);
    GetDlgItem(IDOK)->ShowWindow(SW_HIDE);
    SetDlgItemText(IDCANCEL, _T("Close"));
  }
  // The safe button has the focus.
  GetDlgItem(IDCANCEL)->SetFocus();
  return FALSE;
}

void HostCertificateDialog::OnOK() {
  always_ = IsDlgButtonChecked(IDC_ALWAYS) != 0;
  CDialog::OnOK();
}

CertificateAnswer ask_certificate(TlsProblem problem, const std::string& host, const TlsInfo& info, CWnd* parent) {
  const CString text = to_window(problem_text(problem, host)) +
                       _T(" A different computer could read your data and your password. ")
                       _T("Connect only if you know that the certificate is correct.");
  HostCertificateDialog dialog(text, info, true, parent);
  if (dialog.DoModal() != IDOK) {
    return CertificateAnswer::No;
  }
  return dialog.always() ? CertificateAnswer::Always : CertificateAnswer::Once;
}

}  // namespace openpcomm
