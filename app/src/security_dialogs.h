// SPDX-License-Identifier: AGPL-3.0-only
// The dialogs for the certificates of the user and of the host.
#pragma once

#include <afxwin.h>

#include <vector>

#include "../res/resource.h"
#include "dialog.h"
#include "openpcomm/tls.h"

namespace openpcomm {

/// Selects the certificate of the user and the issuers to trust.
class CertificatesDialog : public Dialog {
 public:
  /// @param settings  The settings to show and to change.
  /// @param parent    The owner window.
  CertificatesDialog(TlsSettings& settings, CWnd* parent);

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;
  afx_msg void OnSelect();
  afx_msg void OnBrowseClient() { browse(IDC_CLIENT_FILE); }
  afx_msg void OnBrowseIssuer() { browse(IDC_ISSUER_FILE); }
  afx_msg void OnForget();
  DECLARE_MESSAGE_MAP()

 private:
  /// The items before the certificates of Windows in the list.
  enum Item { kNone, kAutomatic, kFile, kFirstCertificate };

  CComboBox& list() { return *static_cast<CComboBox*>(GetDlgItem(IDC_CLIENT_CERTIFICATE)); }
  void browse(int id);
  void show_trusted();

  TlsSettings& settings_;
  std::vector<ClientCertificate> certificates_;
  std::string trusted_;
};

/// Shows the certificate of the host. If it has a problem, the user decides
/// to connect or not.
class HostCertificateDialog : public Dialog {
 public:
  /// @param problem  A text about the problem, or about the connection.
  /// @param info     The properties of the connection.
  /// @param decide   True if the user must decide.
  /// @param parent   The owner window.
  HostCertificateDialog(CString problem, const TlsInfo& info, bool decide, CWnd* parent);

  /// Return true if the user always trusts the certificate.
  bool always() const { return always_; }

 protected:
  BOOL OnInitDialog() override;
  void OnOK() override;

 private:
  CString problem_;
  const TlsInfo info_;
  bool decide_;
  bool always_ = false;
};

/// The answer of the user about a certificate that has a problem.
enum class CertificateAnswer { No, Once, Always };

/// Ask the user if the program can use a certificate that has a problem.
/// @param problem  The problem.
/// @param host     The name of the host.
/// @param info     The properties of the connection.
/// @param parent   The owner window.
CertificateAnswer ask_certificate(TlsProblem problem, const std::string& host, const TlsInfo& info, CWnd* parent);

}  // namespace openpcomm
