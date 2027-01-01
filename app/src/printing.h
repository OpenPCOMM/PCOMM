// SPDX-License-Identifier: AGPL-3.0-only
// The print functions of a session window.
#pragma once

#include <afxwin.h>

#include <functional>
#include <string>
#include <vector>

#include "openpcomm/print_layout.h"
#include "openpcomm/profile.h"

namespace openpcomm {

class TerminalView;

/// Sends pages to the place that the settings select: a printer, a PDF file
/// or a text file.
class PageSender {
 public:
  /// Makes the pages for a size of paper.
  using Layout = std::function<std::vector<PrintPage>(PaperSize)>;

  /// @param parent    The owner of the dialogs.
  /// @param settings  The place and the page setup.
  /// @param folder    The folder for a file without a path.
  /// @param code_page The host code page, for a printer definition file and a PDF file.
  PageSender(CWnd* parent, const PrintSettings& settings, CString folder, int code_page)
      : parent_(parent), settings_(settings), folder_(std::move(folder)), code_page_(code_page) {}

  /// Return true if the pages go to a printer with the codes of a printer
  /// definition file.
  bool uses_definition() const { return settings_.target == PrintSettings::Target::Printer && !settings_.definition.empty(); }

  /// Print one job.
  /// @param title   The name of the job.
  /// @param layout  The function that makes the pages.
  /// @return The cause of an error, or an empty text. The text is also empty
  ///         if the user stops.
  CString send(const CString& title, const Layout& layout) const;
  /// Send data that is already in the language of a printer. A file for it has
  /// the extension prn.
  /// @param title  The name of the job.
  /// @param data   The data.
  /// @return The cause of an error, or an empty text.
  CString send_data(const CString& title, const Bytes& data) const;

 private:
  CString file_path(const CString& extension) const;
  CString write(const CString& path, std::string content, const char* separator) const;
  CString printer_problem() const;
  CString send_to_printer(const CString& title, const Layout& layout) const;
  CString send_codes(const CString& title, const Layout& layout) const;
  CString send_to_file(const CString& title, const Layout& layout) const;

  CWnd* parent_;
  const PrintSettings& settings_;
  CString folder_;
  int code_page_;
};

/// Does the print commands of a session window.
class PrintController {
 public:
  /// @param frame    The window of the session.
  /// @param view     The view with the screen.
  /// @param profile  The settings of the session.
  PrintController(CFrameWnd& frame, TerminalView& view, Profile& profile) : frame_(frame), view_(view), profile_(profile) {}

  /// Set the function that gives the folder for files without a path.
  void set_folder(std::function<CString()> folder) { folder_ = std::move(folder); }
  /// Set the function that gives the name of the jobs.
  void set_title(std::function<CString()> title) { title_ = std::move(title); }

  /// Print the screen, or only the marked block.
  /// @param screen  The screen.
  void print_screen(const Screen& screen);
  /// Print a picture of the screen.
  void print_picture();
  /// Keep a copy of the screen, or of the marked block, for later.
  /// @param screen  The screen.
  void collect(const Screen& screen);
  /// Return the number of screens that the user collected.
  std::size_t collected() const { return collection_.size(); }
  /// Print the screens that the user collected, and then forget them.
  void print_collection();
  /// Forget the screens that the user collected.
  void clear_collection() { collection_.clear(); }
  /// Print the text that a VT host sent.
  /// @param text  The text, in UTF-8.
  /// @return The cause of an error, or an empty text.
  CString print_text(const std::string& text);
  /// Print a job of a printer session. After an error, the user can try again.
  /// @param job  The pages, or data for the printer.
  void print_job(const HostJob& job);

  /// Show the setup of the printer.
  void printer_setup();
  /// Show the setup of the page.
  void page_setup();
  /// Show the setup for a picture of the screen.
  void picture_setup();

 private:
  PrintScreen copy(const Screen& screen) const;
  PageSender sender(const PrintSettings& settings) const;
  bool send(const PageSender::Layout& layout);

  CFrameWnd& frame_;
  TerminalView& view_;
  Profile& profile_;
  std::function<CString()> folder_;
  std::function<CString()> title_;
  std::vector<PrintScreen> collection_;
};

}  // namespace openpcomm
