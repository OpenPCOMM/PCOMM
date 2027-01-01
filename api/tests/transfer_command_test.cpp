// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the commands for file transfers. The examples have the forms of
// the public manual.
#include "openpcomm/transfer_command.h"

#include "test.h"

using namespace openpcomm;

namespace {

/// Return the command that starts IND$FILE.
std::string command(const std::string& text, IndFileOptions::Host host) {
  auto parsed = TransferCommand::parse(text);
  if (!parsed) {
    return "error";
  }
  parsed->options.host = host;
  return parsed->local + ": " + parsed->options.command("IND$FILE", true, parsed->host);
}

}  // namespace

TEST(transfer_command) {
  using Host = IndFileOptions::Host;
  CHECK_EQ(command("c:\\a.txt PROFILE EXEC A (ASCII CRLF LRECL 80 RECFM V", Host::Cms),
           "c:\\a.txt: IND$FILE PUT PROFILE EXEC A (ASCII CRLF RECFM V LRECL 80");
  CHECK_EQ(command("c:\\a.txt my.data(mem) ascii crlf lrecl(80) recfm(f) blksize(800) space(5,2) tracks", Host::Tso),
           "c:\\a.txt: IND$FILE PUT my.data(mem) ASCII CRLF RECFM(F) LRECL(80) BLKSIZE(800) SPACE(5,2) TRACKS");
  CHECK_EQ(command("\"c:\\my files\\a\" FILE1", Host::Cics), command("\"c:\\my files\\a\" FILE1 (BINARY QUIET", Host::Cics));
  CHECK_EQ(command("c:\\a.txt", Host::Tso), "error");
  const auto timed = TransferCommand::parse("a b ( TIME 90 NOCLEAR FOO(1)");
  CHECK(timed && timed->timeout == 90 && timed->clear == std::optional(false));
  CHECK_EQ(timed->options.other, "FOO(1)");
}
