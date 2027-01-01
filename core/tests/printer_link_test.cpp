// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/printer_link.h"

#include "openpcomm/profile.h"
#include "test.h"

using namespace openpcomm;
using Owner = OperatorInfo::Owner;

namespace {

/// Return the state of a display.
OperatorInfo display(Owner owner, const std::string& name) {
  OperatorInfo out;
  out.owner = owner;
  out.lu_name = name;
  return out;
}

}  // namespace

TEST(printer_starts_with_the_name_of_the_display) {
  PrinterStart start;
  CHECK(!start.update({}));
  CHECK(!start.update(display(Owner::Text, "")));
  CHECK_EQ(start.update(display(Owner::None, "TCP00001")).value_or("no"), "TCP00001");
  // The printer starts one time for each connection.
  CHECK(!start.update(display(Owner::Application, "TCP00001")));
  CHECK(!start.update({}));
  CHECK_EQ(start.update(display(Owner::None, "TCP00001")).value_or("no"), "TCP00001");
  CHECK_EQ(start.update(display(Owner::None, "TCP00002")).value_or("no"), "TCP00002");
}

TEST(printer_starts_without_a_name) {
  PrinterStart start;
  CHECK_EQ(start.update(display(Owner::Application, "")).value_or("no"), "");
  CHECK(!start.update(display(Owner::Application, "")));
}

TEST(profile_of_a_display_with_a_printer) {
  Profile display = Profile::read(IniFile("[OpenPCOMM]\nPrinterSession=prt.ws\nPrinterSessionCloses=N\n"));
  CHECK_EQ(display.printer_link.file, "prt.ws");
  CHECK(!display.printer_link.close && Profile().printer_link.close);
  IniFile file;
  display.write(file);
  CHECK(Profile::read(file) == display);

  // The printer asks for the one of the display, if it has no own name.
  Profile printer;
  printer.type = SessionType::Printer3270;
  printer.display_lu = "TCP00001";
  CHECK_EQ(printer.options_printer3270().connection.display_lu, "TCP00001");
  CHECK_EQ(printer.options_printer3270().connection.lu_names.size(), 0u);
  printer.lu_names = "PRT1";
  CHECK_EQ(printer.options_printer3270().connection.display_lu, "");
  // The name of the display is only for this connection.
  Profile same = printer;
  same.display_lu.clear();
  CHECK(same == printer);
}

TEST(display_5250_uses_the_name_of_the_printer) {
  Profile printer, display;
  printer.type = SessionType::Printer5250;
  printer.lu_names = "PRT01 PRT02";
  display.use_printer(printer);
  CHECK_EQ(display.associated_printer, "");
  display.type = SessionType::Display5250;
  display.use_printer(printer);
  CHECK_EQ(display.options5250().connection.associated_printer, "PRT01");
  printer.lu_names = "PRT=";
  display.use_printer(printer);
  CHECK_EQ(display.associated_printer, "PRT01");
  display.associated_printer.clear();
  display.use_printer(printer);
  CHECK_EQ(display.associated_printer, "");
}
