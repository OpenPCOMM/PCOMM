// SPDX-License-Identifier: AGPL-3.0-only
#include "printing.h"

#include <afxdlgs.h>

#include <algorithm>
#include <memory>

#include "action_file.h"
#include "openpcomm/pdf_output.h"
#include "openpcomm/print_text.h"
#include "print_dialogs.h"
#include "printer.h"
#include "terminal_view.h"
#include "text.h"

namespace openpcomm {

namespace {

/// Return true if a file exists.
bool exists(const CString& path) { return ::GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES; }

/// Return a name that no file has: "a.pdf", "a-2.pdf", "a-3.pdf".
/// @param path  The first name.
CString free_name(const CString& path) {
  const int dot = path.ReverseFind(_T('.'));
  const CString start = dot < 0 ? path : path.Left(dot), end = dot < 0 ? CString() : path.Mid(dot);
  CString out = path;
  for (int number = 2; exists(out); ++number) {
    out.Format(_T("%s-%d%s"), static_cast<LPCTSTR>(start), number, static_cast<LPCTSTR>(end));
  }
  return out;
}

}  // namespace

CString PageSender::send(const CString& title, const Layout& layout) const {
  return settings_.target == PrintSettings::Target::Printer ? send_to_printer(title, layout) : send_to_file(title, layout);
}

CString PageSender::send_to_printer(const CString& title, const Layout& layout) const {
  const auto printer = settings_.ask ? WindowsPrinter::ask(settings_, parent_) : WindowsPrinter::open(settings_);
  if (!printer) {
    if (settings_.ask) {
      return {};
    }
    return settings_.printer.empty() ? CString(_T("Windows has no default printer."))
                                     : _T("Windows does not have the printer ") + to_window(settings_.printer) + _T(".");
  }
  const PrintDocument document{window_to_utf8(title), layout(printer->paper())};
  return printer->print(document, to_window(settings_.page.font)) ? CString()
                                                                  : CString(_T("The printer cannot print the pages."));
}

CString PageSender::send_to_file(const CString& title, const Layout& layout) const {
  const bool pdf = settings_.target == PrintSettings::Target::Pdf;
  CString path = with_folder(to_window(settings_.file), folder_);
  const bool append = settings_.append && !pdf && !settings_.file.empty();
  if (settings_.file.empty()) {
    path = ask_action_file(false, pdf ? _T("pdf") : _T("txt"), folder_, CString(), parent_);
    if (path.IsEmpty()) {
      return {};
    }
  } else if (!append) {
    path = free_name(path);
  }
  const PaperSize paper = settings_.page.paper.landscape(settings_.page.landscape);
  const PrintDocument document{window_to_utf8(title), layout(paper)};
  const auto output = pdf ? std::unique_ptr<PrintOutput>(new PdfOutput(font_file(to_window(settings_.page.font))))
                          : std::unique_ptr<PrintOutput>(new TextOutput);
  std::string content = output->write(document);
  if (append && exists(path)) {
    const auto old = read_file(path);
    if (!old) {
      return _T("The program cannot read the file ") + path + _T(".");
    }
    content = *old + "\f" + content;
  }
  return write_file(path, content) ? CString() : _T("The program cannot write the file ") + path + _T(".");
}

/// Return a copy of the marked block, or of the full screen.
PrintScreen PrintController::copy(const Screen& screen) const {
  const Block all{0, 0, screen.rows(), screen.columns()};
  return {screen, view_.mark().value_or(all), profile_.appearance.colors};
}

/// Print one job that the user started.
/// @param layout  The function that makes the pages.
/// @return False if there is an error.
bool PrintController::send(const PageSender::Layout& layout) {
  const CString error = PageSender(&frame_, profile_.print, folder_()).send(title_(), layout);
  if (!error.IsEmpty()) {
    frame_.MessageBox(error, _T("Print"), MB_ICONEXCLAMATION);
  }
  return error.IsEmpty();
}

void PrintController::print_screen(const Screen& screen) {
  const PrintScreen page = copy(screen);
  send([&](PaperSize paper) { return print_screens({&page, 1}, profile_.print.page, paper); });
}

void PrintController::collect(const Screen& screen) {
  collection_.push_back(copy(screen));
  CString text;
  text.Format(_T("Screens in the print collection: %u"), static_cast<unsigned>(collection_.size()));
  frame_.SetMessageText(text);
}

void PrintController::print_collection() {
  if (send([&](PaperSize paper) { return print_screens(collection_, profile_.print.page, paper); })) {
    clear_collection();
  }
}

void PrintController::print_picture() {
  if (profile_.print.target == PrintSettings::Target::Text) {
    frame_.MessageBox(_T("A text file cannot have a picture. Select a printer or a PDF file in Printer Setup."),
                      _T("Print Graphics"), MB_ICONEXCLAMATION);
    return;
  }
  PrintPicture picture = view_.picture();
  if (profile_.print.on_white) {
    const std::uint32_t background = profile_.appearance.colors[static_cast<int>(Color::Neutral)];
    for (std::uint32_t& pixel : picture.pixels) {
      // White characters would not be visible on the paper.
      pixel = pixel == background ? 0xffffff : pixel == 0xffffff ? 0 : pixel;
    }
  }
  send([&](PaperSize paper) {
    return std::vector<PrintPage>{openpcomm::print_picture(picture, profile_.print.page, paper, profile_.print.divisor)};
  });
}

CString PrintController::print_text(const std::string& text) {
  const PrintText content(text);
  return PageSender(&frame_, profile_.print, folder_()).send(title_(), [&](PaperSize paper) {
    return print_pages(content, profile_.print.page, paper);
  });
}

void PrintController::printer_setup() { PrinterSetupDialog(profile_, folder_(), &frame_).DoModal(); }
void PrintController::page_setup() { PageSetupDialog(profile_, &frame_).DoModal(); }
void PrintController::picture_setup() { PictureSetupDialog(profile_, &frame_).DoModal(); }

}  // namespace openpcomm
