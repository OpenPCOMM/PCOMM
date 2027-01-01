// SPDX-License-Identifier: AGPL-3.0-only
#include "printing.h"

#include <afxdlgs.h>

#include <algorithm>
#include <memory>

#include "action_file.h"
#include "openpcomm/pdf_output.h"
#include "openpcomm/print_text.h"
#include "openpcomm/printer_definition.h"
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
  return uses_definition()                                       ? send_codes(title, layout)
         : settings_.target == PrintSettings::Target::Printer ? send_to_printer(title, layout)
                                                                : send_to_file(title, layout);
}

/// Return the cause if Windows cannot open the printer of the settings.
CString PageSender::printer_problem() const {
  return settings_.printer.empty() ? CString(_T("Windows has no default printer."))
                                   : _T("Windows does not have the printer ") + to_window(settings_.printer) + _T(".");
}

CString PageSender::send_to_printer(const CString& title, const Layout& layout) const {
  const auto printer = settings_.ask ? WindowsPrinter::ask(settings_, parent_) : WindowsPrinter::open(settings_);
  if (!printer) {
    return settings_.ask ? CString() : printer_problem();
  }
  const PrintDocument document{window_to_utf8(title), layout(printer->paper())};
  return printer->print(document, to_window(settings_.page.font), code_page_) ? CString()
                                                                  : CString(_T("The printer cannot print the pages."));
}

/// Print with the codes of the printer definition file. The printer driver
/// does not use the data.
CString PageSender::send_codes(const CString& title, const Layout& layout) const {
  const CString path = with_folder(to_window(settings_.definition), folder_);
  const auto text = read_file(path);
  if (!text) {
    return _T("The program cannot read the printer definition file ") + path + _T(".");
  }
  const CodePage* const host = CodePage::find(code_page_);
  const PrinterDefinition definition(*text, host != nullptr ? *host : *CodePage::find(37));
  if (!definition.problem().empty()) {
    return _T("The printer definition file ") + path + _T(" has an error.\n") + to_window(definition.problem());
  }
  const auto printer = WindowsPrinter::open(settings_);
  if (!printer) {
    return printer_problem();
  }
  // The codes select the orientation, and not the printer driver.
  PaperSize paper = printer->paper().landscape(settings_.page.landscape);
  paper.continuous = !definition.has_sheets();
  const PrintDocument document{window_to_utf8(title), layout(paper)};
  const std::string data = DefinitionOutput(definition, settings_.page.landscape).write(document);
  return send_data(title, Bytes(data.begin(), data.end()));
}

/// Return the path of the output file. It asks the user if the settings have
/// no file.
/// @param extension  The extension for a new file.
/// @return An empty text if the user stops.
CString PageSender::file_path(const CString& extension) const {
  return settings_.file.empty() ? ask_action_file(false, extension, folder_, CString(), parent_)
                                : with_folder(to_window(settings_.file), folder_);
}

/// Write one job to a file.
/// @param path       The path. An empty path has no function.
/// @param content    The data.
/// @param separator  The text between two jobs in one file, or nullptr if
///                   each job has its own file.
/// @return The cause of an error, or an empty text.
CString PageSender::write(const CString& path, std::string content, const char* separator) const {
  if (path.IsEmpty()) {
    return {};
  }
  // The user already confirmed to replace a file from the dialog.
  const bool append = separator != nullptr && settings_.append && !settings_.file.empty();
  const CString target = append || settings_.file.empty() ? path : free_name(path);
  if (append && exists(target)) {
    const auto old = read_file(target);
    if (!old) {
      return _T("The program cannot read the file ") + target + _T(".");
    }
    content = *old + separator + content;
  }
  return write_file(target, content) ? CString() : _T("The program cannot write the file ") + target + _T(".");
}

CString PageSender::send_to_file(const CString& title, const Layout& layout) const {
  const bool pdf = settings_.target == PrintSettings::Target::Pdf;
  const CString path = file_path(pdf ? _T("pdf") : _T("txt"));
  const PaperSize paper = settings_.page.paper.landscape(settings_.page.landscape);
  const PrintDocument document{window_to_utf8(title), layout(paper)};
  const auto output = pdf ? std::unique_ptr<PrintOutput>(new PdfOutput(font_file(to_window(settings_.page.font)), code_page_))
                          : std::unique_ptr<PrintOutput>(new TextOutput);
  return write(path, output->write(document), pdf ? nullptr : "\f");
}

CString PageSender::send_data(const CString& title, const Bytes& data) const {
  if (settings_.target == PrintSettings::Target::Printer) {
    return openpcomm::send_to_printer(settings_, title, data) ? CString() : CString(_T("The program cannot send the data to the printer."));
  }
  CString path = file_path(_T("prn"));
  if (const int dot = path.ReverseFind(_T('.')); dot > 0 && !settings_.file.empty()) {
    path = path.Left(dot) + _T(".prn");
  }
  return write(path, std::string(data.begin(), data.end()), nullptr);
}

/// Return a copy of the marked block, or of the full screen.
PrintScreen PrintController::copy(const Screen& screen) const {
  const Block all{0, 0, screen.rows(), screen.columns()};
  return {screen, view_.mark().value_or(all), profile_.appearance.colors};
}

/// Return the object that prints with some settings.
PageSender PrintController::sender(const PrintSettings& settings) const {
  return {&frame_, settings, folder_(), profile_.code_page};
}

/// Print one job that the user started.
/// @param layout  The function that makes the pages.
/// @return False if there is an error.
bool PrintController::send(const PageSender::Layout& layout) {
  const CString error = sender(profile_.print).send(title_(), layout);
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
  if (profile_.print.target == PrintSettings::Target::Text || sender(profile_.print).uses_definition()) {
    frame_.MessageBox(_T("A text file and a printer definition file cannot print a picture. Select a printer without ")
                      _T("a definition file, or a PDF file, in Printer Setup."),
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
  return sender(profile_.print).send(title_(), [&](PaperSize paper) {
    return print_pages(content, profile_.print.page, paper);
  });
}

void PrintController::print_job(const HostJob& job) {
  PrintSettings settings = profile_.print;
  if (profile_.host_print.auto_orient && is_better_in_landscape(job.pages, settings.page)) {
    settings.page.landscape = true;
  }
  const PageSender output = sender(settings);
  const auto layout = [&](PaperSize paper) { return fit_pages(job.pages, settings.page, paper); };
  const auto send = [&] { return job.raw.empty() ? output.send(title_(), layout) : output.send_data(title_(), job.raw); };
  // The host does not keep the job, thus an error must not lose it.
  for (CString error = send(); !error.IsEmpty(); error = send()) {
    error += _T("\n\nCorrect the problem and select Retry. Cancel removes the print job.");
    if (frame_.MessageBox(error, _T("Print"), MB_ICONEXCLAMATION | MB_RETRYCANCEL) != IDRETRY) {
      return;
    }
  }
}

void PrintController::printer_setup() { PrinterSetupDialog(profile_, folder_(), &frame_).DoModal(); }
void PrintController::page_setup() { PageSetupDialog(profile_, &frame_).DoModal(); }
void PrintController::picture_setup() { PictureSetupDialog(profile_, &frame_).DoModal(); }

}  // namespace openpcomm
