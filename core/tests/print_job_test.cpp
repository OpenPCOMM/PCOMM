// SPDX-License-Identifier: AGPL-3.0-only
// Compares the pages of saved print jobs with the approved pages. The format
// of the files is in docs/testing.md.
#include <filesystem>
#include <fstream>
#include <sstream>

#include "host_script.h"
#include "openpcomm/print_settings.h"
#include "openpcomm/printer3270.h"
#include "openpcomm/printer_session.h"
#include "openpcomm/utf8.h"
#include "test.h"

using namespace openpcomm;

namespace {

/// Return the pages of a job as text: one line for each page and each run.
std::string describe(const HostJob& job) {
  std::ostringstream out;
  out << "job\n" << std::hex;
  if (!job.raw.empty()) {
    out << "raw";
    for (const std::uint8_t byte : job.raw) {
      out << (byte < 16 ? " 0" : " ") << int{byte};
    }
    out << '\n';
  }
  for (const PrintPage& page : job.pages) {
    out << std::dec << "page " << page.paper.width << ' ' << page.paper.height;
    if (page.drawer != 0) {
      out << " drawer " << page.drawer;
    }
    out << '\n';
    for (const PrintRun& run : page.runs) {
      const PrintStyle& style = run.style;
      out << std::dec << "run " << run.x << ' ' << run.y << ' ' << run.pitch << ' ' << run.height << (style.bold ? " bold" : "")
          << (style.underline ? " underline" : "") << (style.reverse ? " reverse" : "") << (style.stretched ? " wide" : "");
      if (style.color != 0) {
        out << " color " << std::hex << style.color;
      }
      std::string text;
      for (const char32_t c : run.text) {
        append_utf8(text, c);
      }
      out << " |" << text;
      for (const std::uint8_t byte : run.data) {
        out << std::hex << (byte < 16 ? " 0" : " ") << int{byte};
      }
      out << '\n';
    }
  }
  return out.str();
}

/// A saved job.
struct SavedJob {
  std::string settings = "[printers]\n";
  std::vector<std::pair<std::string, Bytes>> records;  ///< The type of each record, and its data.
  std::string expected;
  int code_page = 37;
  explicit SavedJob(const std::filesystem::path& path);

  /// Print the records.
  /// @param damage  A function that can change the data of a record.
  /// @return The complete jobs.
  template <typename Damage>
  std::vector<HostJob> print(Damage damage) const;
};

/// Read a file.
SavedJob::SavedJob(const std::filesystem::path& path) {
  std::ifstream file(path);
  for (std::string line; std::getline(file, line);) {
    const std::size_t space = line.find(' ');
    const std::string command = line.substr(0, space), argument = space == std::string::npos ? "" : line.substr(space + 1);
    if (command == "set") {
      settings += argument + "\n";
    } else if (command == "codepage") {
      code_page = std::stoi(argument);
    } else if (command == "scs" || command == "lu3" || command == "scs5250" || command == "end") {
      records.emplace_back(command, test::bytes(argument));
    } else if (command == "job" || command == "raw" || command == "page" || command == "run") {
      expected += line + "\n";
    }
  }
  CHECK(!records.empty());
  CHECK(!expected.empty());
}

template <typename Damage>
std::vector<HostJob> SavedJob::print(Damage damage) const {
  Printer3270::Options options;
  options.print = read_host_print(IniFile(settings));
  options.codepage = CodePage::find(code_page);
  CHECK(options.codepage != nullptr);
  Printer3270 printer(options);
  Printer5250 printer5250(options);
  for (auto [type, data] : records) {
    const bool changed = damage(data);
    if (type == "scs5250") {
      printer5250.receive(data);
    } else if (type == "end") {
      printer.end_job();
      printer5250.end_job();
    } else {
      const CommandResult result = type == "scs" ? printer.receive_scs(data) : printer.receive_3270(data);
      CHECK(changed || result == CommandResult::Done);
    }
  }
  printer.end_job(true);
  printer5250.end_job();
  std::vector<HostJob> out;
  const auto take = [&out](HostPrinter& source) {
    while (auto job = source.take_job()) {
      out.push_back(std::move(*job));
    }
  };
  take(printer);
  take(printer5250);
  return out;
}

}  // namespace

TEST(print_jobs_have_the_approved_pages) {
  int count = 0;
  for (const auto& entry : std::filesystem::directory_iterator(OPENPCOMM_TEST_DATA "/jobs")) {
    const SavedJob saved(entry.path());
    std::string actual;
    for (const HostJob& job : saved.print([](Bytes&) { return false; })) {
      actual += describe(job);
    }
    test::equal(actual, saved.expected, "the pages", entry.path().filename().string().c_str(), 0);
    ++count;
  }
  CHECK(count >= 30);
}

TEST(damaged_print_jobs_are_safe) {
  std::uint32_t state = 3287;
  const auto random = [&state] { return state = state * 1664525 + 1013904223, state >> 16; };
  const auto damage = [&random](Bytes& data) {
    for (unsigned count = random() % 4; count > 0 && !data.empty(); --count) {
      data[random() % data.size()] = static_cast<std::uint8_t>(random());
    }
    return true;
  };
  for (const auto& entry : std::filesystem::directory_iterator(OPENPCOMM_TEST_DATA "/jobs")) {
    const SavedJob saved(entry.path());
    for (int i = 0; i < 100; ++i) {
      for (const HostJob& job : saved.print(damage)) {
        fit_pages(job.pages, {}, {});
        CHECK(job.pages.size() < 1000);
      }
    }
  }
}

TEST(host_pages_become_smaller_for_the_paper) {
  HostPrintOptions options;
  HostPages host(options);
  host.to_column(132);
  host.put(U'X');
  host.to_line(66);
  host.to_column(1);
  host.style.color = 0xd00000;
  host.put(U'Y');
  const auto job = host.take();
  PageSetup setup;  // A margin of 1/2 inch on the paper Letter.
  const auto pages = fit_pages(job.pages, setup, {});
  CHECK_EQ(pages.size(), 1u);
  // 132 characters in 13.2 inches become 7.5 inches, and 11 inches become 10.
  const PrintRun &first = pages[0].runs[0], &last = pages[0].runs[1];
  CHECK_EQ(first.pitch, 10800 / 132);
  CHECK_EQ(first.x, 720 + 131 * 10800 / 132);
  CHECK_EQ(last.y, 720 + 65 * 240 * 10 / 11);
  CHECK_EQ(last.style.color, 0u);
  setup.color = true;
  CHECK_EQ(fit_pages(job.pages, setup, {})[0].runs[1].style.color, 0xd00000u);
  // A short line keeps its size on wide paper.
  host.put(U'Z');
  CHECK_EQ(fit_pages(host.take().pages, setup, {kInch * 15, kInch * 12})[0].runs[0].pitch, 144);
}

TEST(print_jobs_can_become_one_job) {
  PrinterSession3270::Options options;
  options.printer.print.join_seconds = 5;
  options.connection.tn3270e = false;
  PrinterSession3270 session(options);
  Session::Clock::time_point now{};
  session.connected(now);
  session.receive(test::bytes("IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL "
                              "END-OF-RECORD IAC DO BINARY IAC WILL BINARY"), now);
  const auto print = [&](const char* text) {
    session.receive(test::bytes(std::string("00 \"") + text + "\" IAC EOR IAC f5"), now);
    return session.take_job(now).has_value();
  };
  CHECK(!print("A"));
  now += std::chrono::seconds(4);
  CHECK(!print("B"));
  now += std::chrono::seconds(4);
  CHECK(!session.take_job(now));
  now += std::chrono::seconds(1);
  const auto job = session.take_job(now);
  CHECK(job && job->pages.size() == 2);
  // The end of the connection also ends the wait.
  CHECK(!print("C"));
  session.disconnected();
  CHECK(session.take_job(now).has_value());
  CHECK(!session.take_job(now));
}

TEST(wide_jobs_are_better_in_landscape) {
  const auto pages_with = [](int columns, int lines) {
    PrintPage page;
    page.paper.height = lines * kInch / 6;
    page.runs.emplace_back().text = std::u32string(columns, U'x');
    return std::vector<PrintPage>{page};
  };
  PageSetup setup;
  CHECK(!is_better_in_landscape(pages_with(80, 66), setup));
  CHECK(is_better_in_landscape(pages_with(132, 66), setup));
  CHECK(!is_better_in_landscape(pages_with(132, 132), setup));
  // A usual line always prints on portrait paper.
  CHECK(!is_better_in_landscape(pages_with(60, 20), setup));
}
