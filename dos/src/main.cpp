// SPDX-License-Identifier: AGPL-3.0-only
// The start of the DOS program.
#include <dosnet.h>

#include <csignal>
#include <cstdio>
#include <cstring>

#include "dos_console.h"
#include "files.h"
#include "openpcomm/tcp_link.h"
#include "program.h"

using namespace openpcomm;

namespace {

/// Return the cause if the computer has no network, or an empty text.
std::string network_problem() {
  switch (dosnet_error) {
    case DOSNET_NO_DRIVER: return "There is no packet driver. Load it, then start OpenPCOMM again.";
    case DOSNET_NO_ADDRESS: return "The network gave no address (DHCP). Examine the cable and WATTCP.CFG.";
    case DOSNET_BAD_CONFIG: return "The file WATTCP.CFG has an incorrect value.";
    default: return {};
  }
}

/// Open the files of the command line.
/// @param program  The program.
/// @param path     A profile (.WS) or a group of profiles (.OPG).
void open_file(dos::Program& program, const std::string& path) {
  if (!dos::has_extension(path, ".OPG")) {
    program.open_profile(path);
    return;
  }
  for (const std::string& profile : SessionGroup::read(IniFile(dos::read_file(path).value_or(""))).profiles) {
    program.open_profile(profile);
  }
}

}  // namespace

/// Start the program.
/// @param argc  The number of arguments.
/// @param argv  The profiles and groups to open.
/// @return 0, or 1 if the computer cannot show the program.
int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "/?") == 0) {
    std::puts("OPENPCOM [PROFILE.WS | GROUP.OPG]...\n\nA terminal emulator for 3270 and 5250 hosts.");
    return 0;
  }
  if (!dos::DosConsole::has_vga()) {
    std::puts("OpenPCOMM needs a VGA display with color.");
    return 1;
  }
  // Ctrl+C and Ctrl+Pause are keys of the session.
  std::signal(SIGINT, SIG_IGN);
  dos::DosConsole console;
  dos::Program program(console, {.make_link = [](const Profile& profile) {
                                   return std::make_unique<TcpLink>(profile.host, profile.port);
                                 },
                                 .network_problem = network_problem});
  for (int i = 1; i < argc; ++i) {
    open_file(program, argv[i]);
  }
  program.start();
  while (!program.finished()) {
    if (!program.step(dos::Program::Clock::now())) {
      console.idle();
    }
  }
  return 0;
}
