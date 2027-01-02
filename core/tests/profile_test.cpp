// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/profile.h"

#include "test.h"

using namespace openpcomm;

namespace {

// A profile with a comment and with settings that the program does not know.
const std::string kSample =
    "[Profile]\r\nID=WS\r\nVersion=9\r\n\r\n"
    "; A comment\r\n"
    "[Telnet3270]\r\nHostName=host.example\r\nHostPortNumber=992\r\nLUName=LU01\r\nSecurity=N\r\n\r\n"
    "[Communication]\r\nLink=telnet3270\r\nSession=3270\r\nAutoConnect=N\r\n"
    "[3270]\r\nScreenSize=32x80\r\nHostCodePage=037-U\r\nQueryReplyMode=Auto\r\n";

}  // namespace

TEST(profile_reads_a_file) {
  const IniFile file(kSample);
  const Profile profile = Profile::read(file);
  CHECK_EQ(profile.host, "host.example");
  CHECK_EQ(profile.port, 992);
  CHECK_EQ(profile.lu_names, "LU01");
  CHECK(!profile.auto_connect);
  CHECK((profile.screen_size == ScreenSize{32, 80}));
  CHECK_EQ(profile.code_page, 37);
  CHECK_EQ(Profile::problem(file), "");
}

TEST(profile_keeps_unknown_settings) {
  IniFile file(kSample);
  Profile profile = Profile::read(file);
  profile.write(file);
  CHECK_EQ(file.text(), kSample);
  profile.port = 23;
  profile.auto_reconnect = false;
  profile.write(file);
  std::string expected = kSample;
  expected.replace(expected.find("992"), 3, "23");
  expected.insert(expected.find("\r\n\r\n[Comm") + 2, "AutoReconnect=N\r\n");
  CHECK_EQ(file.text(), expected);
}

TEST(profile_keyboard) {
  // The names are the ones of files that users have.
  const auto read = [](const std::string& text) { return Profile::read(IniFile(text)).keyboard; };
  CHECK((read("[Keyboard]\nCuaKeyboard=2\nIBMDefaultKeyboard=N\nDefaultKeyboard=C:\\a b.KMP\n") ==
         KeyboardSettings{KeyboardLayout::Standard, "C:\\a b.KMP"}));
  CHECK((read("[Keyboard]\nIBMDefaultKeyboard=Y\nDefaultKeyboard=a.kmp\n") ==
         KeyboardSettings{KeyboardLayout::Classic, ""}));
  IniFile file;
  Profile profile;
  for (const KeyboardSettings& settings :
       {KeyboardSettings{KeyboardLayout::Classic, ""}, KeyboardSettings{KeyboardLayout::Standard, "x.kmp"},
        KeyboardSettings{KeyboardLayout::Combined, ""}, KeyboardSettings{}}) {
    profile.keyboard = settings;
    profile.write(file);
    CHECK((Profile::read(file).keyboard == settings));
  }
}

TEST(profile_writes_all_settings) {
  Profile profile;
  profile.host = "::1";
  profile.port = 3270;
  profile.auto_connect = profile.auto_reconnect = profile.tn3270e = profile.host_graphics = false;
  profile.keep_alive = {KeepAlive::Method::TimingMark, std::chrono::seconds(30)};
  profile.lu_names = "A B,C";
  profile.screen_size = {62, 160};
  profile.code_page = 1140;
  Appearance& look = profile.appearance;
  look = {.font = "Terminal", .automatic_font = false, .font_height = 20, .colors = look.colors,
          .cursor = CursorShape::Block, .cursor_blink = false, .rule_lines = RuleLines::Cross, .toolbar = false,
          .response_time = true, .status_bar = false, .window = {-5, 10, 700, 500}, .menu_bar = false,
          .sound = false, .title = "My host", .title_letter = false, .title_size = false,
          .title_host = false, .icon_file = "a.ico", .full_screen = true, .full_screen_bars = true,
          .toolbar_file = "c.bar", .toolbar_style = ToolbarStyle::Text};
  look.colors[3] = 0x123456;
  IniFile file;
  profile.write(file);
  CHECK(Profile::read(IniFile(file.text())) == profile);
  CHECK((profile.options3270().lu_names == std::vector<std::string>{"A", "B", "C"}));
}

TEST(profile_refuses_bad_values) {
  const Profile profile = Profile::read(IniFile(
      "[telnet3270]\nhostport=1\nHostPortNumber=99999\n[3270]\nScreenSize=255x255\nHostCodePage=x\n"
      "[OpenPCOMM]\nCursor=9\nWindow=1,2\nColor0=zz\n"));
  CHECK(profile == Profile{});
  CHECK(!Profile::problem(IniFile("[Communication]\nLink=slan\n")).empty());
  CHECK(!Profile::problem(IniFile("[Communication]\nSession=VT\n")).empty());
  CHECK(Profile::problem(IniFile("[Communication]\nLink=telnetvt\nSession=VT\n")).empty());
  CHECK(!Profile::problem(IniFile("[Communication]\nLink=telnetvt\nSession=VT\n"), {.vt = false}).empty());
  CHECK(!Profile::problem(IniFile("[Communication]\nSession=5250\n")).empty());
  CHECK(Profile::problem(IniFile("[Communication]\nLink=telnet5250\nSession=5250\n")).empty());
  // A program must not send data without encryption if the user asked for it.
  for (const char* text : {"[Telnet3270]\nSecurity=Y\n",
                           "[Communication]\nLink=telnet5250\nSession=5250\n[Telnet5250]\nSecurity=Y\n"}) {
    CHECK(!Profile::problem(IniFile(text), {.tls = false}).empty());
    CHECK(Profile::problem(IniFile(text)).empty());
    CHECK(Profile::read(IniFile(text)).tls.start == TlsStart::Immediate);
  }
}

TEST(profile_keeps_the_settings_of_an_sna_connection) {
  const std::string text = "[Communication]\nLink=sna-ethernet\nSession=5250\n[OpenPCOMM]\nSNAUnit=3\nSNANumber=12345\n"
                           "SNAHostAddress=400000000001\nSNAHostSAP=8\nSNABlock=99999\n";
  CHECK(Profile::problem(IniFile(text)).empty());
  CHECK(!Profile::problem(IniFile(text), {.sna = false}).empty());
  Profile profile = Profile::read(IniFile(text));
  CHECK(profile.sna.link == SnaLinkType::Ethernet);
  CHECK_EQ(profile.sna.unit, 3);
  CHECK_EQ(profile.sna.number, 0x12345);
  CHECK_EQ(profile.sna.host_service, 8);
  CHECK_EQ(profile.sna.block, 0);  // The value in the file is too large.
  CHECK_EQ(profile.host_name(), "400000000001");
  profile.sna.link = SnaLinkType::Sdlc;
  profile.sna.station = 0xc2;
  profile.sna.maximum = 1024;
  IniFile file(text);
  profile.write(file);
  CHECK_EQ(file.get("Communication", "Link", ""), "sna-sdlc");
  CHECK_EQ(file.get("OpenPCOMM", "SNAStation", ""), "C2");
  CHECK_EQ(file.get("OpenPCOMM", "SNAMaxData", ""), "1024");
  CHECK(Profile::read(file) == profile);
  // LU 6.2 is necessary for these types, and a choice for the others.
  CHECK(!profile.sna.uses_peer());
  profile.sna.link = SnaLinkType::Enterprise;
  profile.sna.name = "NET.PC";
  profile.sna.host_name = "NET.HOST";
  profile.write(file);
  CHECK_EQ(file.get("Communication", "Link", ""), "sna-ee");
  CHECK_EQ(file.get("OpenPCOMM", "SNAHostName", ""), "NET.HOST");
  CHECK(Profile::read(file) == profile && profile.sna.uses_peer());
  CHECK(Profile::problem(file).empty());
  file.set("OpenPCOMM", "SNAName", "PC");
  CHECK(!Profile::problem(file).empty());
  CHECK(SnaSettings::is_complete_name("NET1.A#345678"));
  for (const char* wrong : {"NET", "NET.", ".PC", "NET.1PC", "NET.A23456789", "net.pc", "NET.PC.A"}) {
    CHECK(!SnaSettings::is_complete_name(wrong));
  }
  // Telnet again. A VT display never has SNA.
  profile.sna.link = SnaLinkType::None;
  profile.write(file);
  CHECK_EQ(file.get("Communication", "Link", ""), "telnet5250");
  CHECK(!Profile::problem(IniFile("[Communication]\nLink=sna-sdlc\nSession=VT\n")).empty());
}

TEST(profile_security) {
  Profile profile;
  profile.tls = {TlsStart::Telnet, std::string(64, 'a'), "C:\\issuers.pem", "file:C:\\me.pem", true};
  profile.express_application = "CICSA";
  IniFile file;
  profile.write(file);
  CHECK_EQ(file.get("Telnet3270", "Security", ""), "Y");
  CHECK(Profile::read(file) == profile);
  CHECK_EQ(profile.options3270().express_application, "CICSA");
  // The user changes the start and then removes the security.
  for (const TlsStart start : {TlsStart::Immediate, TlsStart::Never, TlsStart::Telnet}) {
    profile.tls.start = start;
    profile.write(file);
    CHECK(Profile::read(file) == profile);
  }
}

TEST(profile_kerberos) {
  Profile profile;
  profile.type = SessionType::Display5250;
  CHECK(!profile.options5250().connection.sign_on);
  profile.sign_on.method = SignOn::Method::Kerberos;
  IniFile file;
  profile.write(file);
  const Profile copy = Profile::read(file);
  CHECK(copy == profile);
  // The ticket replaces the user name and the password.
  CHECK(!copy.wants_password());
  CHECK(copy.options5250().connection.sign_on.has_value());
}

TEST(profile_for_5250) {
  Profile profile;
  profile.type = SessionType::Display5250;
  profile.host = "host.example";
  profile.screen_size = {27, 132};
  profile.lu_names = "PC= PRT1";
  profile.associated_printer = "PRT01";
  profile.enhanced = false;
  profile.sign_on = {"quser", "secret", SignOn::Method::Des, "QGPL", "MAIN", "*NONE"};
  IniFile file;
  profile.write(file);
  CHECK_EQ(file.get("Telnet5250", "WorkStationID", ""), "PC= PRT1");
  CHECK_EQ(file.get("5250", "ScreenSize", ""), "27x132");
  // The password must not be in the file.
  CHECK(file.text().find("secret") == std::string::npos);
  const Profile copy = Profile::read(file);
  CHECK(copy == profile);
  CHECK_EQ(copy.sign_on.password, "");
  CHECK(copy.wants_password());
  const Session5250::Options options = copy.options5250();
  CHECK_EQ(options.terminal.model.name, "3477-FC");
  CHECK(!options.terminal.model.enhanced);
  CHECK_EQ(options.connection.device_names.size(), 2u);
  CHECK(copy.make_session()->keyboard() == KeyboardType::Keyboard5250);
  // A 5250 display has only two sizes.
  CHECK((Profile::read(IniFile("[Communication]\nSession=5250\n[5250]\nScreenSize=43x80\n")).screen_size == ScreenSize{}));
  // The user can change the type of a session.
  profile = copy;
  profile.type = SessionType::Display3270;
  profile.write(file);
  CHECK_EQ(Profile::problem(file), "");
  CHECK(Profile::read(file).type == SessionType::Display3270);
  CHECK_EQ(Profile::read(file).host, "host.example");
}

TEST(profile_for_vt) {
  Profile profile;
  profile.type = SessionType::DisplayVt;
  profile.host = "host.example";
  profile.screen_size = {144, 132};
  profile.vt.terminal = {"VT340", VtEncoding::Latin9, {}, 500, "answer", false, true};
  profile.vt.host_printing = false;
  profile.vt.backspace_is_delete = false;
  IniFile file;
  profile.write(file);
  CHECK_EQ(file.get("TelnetVT", "HostName", ""), "host.example");
  CHECK_EQ(file.get("OpenPCOMM", "VTCharacterSet", ""), "ISO8859-15");
  const Profile copy = Profile::read(file);
  CHECK(copy == profile);
  CHECK(!copy.wants_password());
  const auto session = copy.make_session();
  CHECK(session->keyboard() == KeyboardType::KeyboardVt);
  CHECK_EQ(session->screen().rows(), 144);
  // A wrong value gives the default.
  CHECK(Profile::read(IniFile("[OpenPCOMM]\nVTMachine=x\nVTCharacterSet=x\nVTHistory=-1\n")) == Profile{});
}

TEST(ini_file_reads_utf16) {
  const char bytes[] = "\xff\xfe[\0A\0]\0\n\0k\0=\0\xe9\0\n\0";
  CHECK_EQ(IniFile(std::string(bytes, sizeof bytes - 1)).get("a", "K", ""), "\xc3\xa9");
}

TEST(session_group) {
  const SessionGroup group{{"a.ws", "C:\\b c.ws"}};
  CHECK(SessionGroup::read(IniFile(group.to_file().text())).profiles == group.profiles);
}

TEST(profile_keeps_the_edit_settings) {
  const Profile read = Profile::read(IniFile("[Edit]\nAutoCopy=Y\nTrimRectRemainAfterEdit=Y\nSylk=N\nConvertToNumeric=N\n"));
  CHECK(read.edit.auto_copy && read.edit.keep_mark && !read.edit.table.split && !read.edit.table.numbers);
  CHECK(read.edit.table.skip_rules);
  Profile changed;
  changed.edit = {true, true, true, {PasteRules::Flow::Fields, true, true}, {false, false, false}};
  IniFile file;
  changed.write(file);
  CHECK(Profile::read(file) == changed);
}

TEST(profile_keeps_the_pointer_settings) {
  CHECK_EQ(Profile::read(IniFile("[Poppad]\nDefaultPoppad=C:\\my.pmp\n")).pointer.keypad_file, "C:\\my.pmp");
  Profile changed;
  changed.pointer = {"a.pmp", "b.mmp", true, {true, false, false, true, true, true}};
  IniFile file;
  changed.write(file);
  CHECK(Profile::read(file) == changed);
}

TEST(profile_of_a_printer_session) {
  const std::string text =
      "[Profile]\nID=WS\nVersion=9\n[Communication]\nLink=telnet3270\nSession=3270\n[Telnet3270]\nHostName=h\nLUName=PRT1\n"
      "[printers]\nMPP=80\nMPL=60\nPRTOPT1=N\nPRTOPT4=N\nTerminateTime=30\nATRN=N\n[OpenPCOMM]\nSessionType=Printer\n";
  const IniFile file(text);
  CHECK_EQ(Profile::problem(file), "");
  CHECK(!Profile::problem(file, {.printer = false}).empty());
  Profile profile = Profile::read(file);
  CHECK(profile.type == SessionType::Printer3270);
  const HostPrintOptions& print = profile.host_print;
  CHECK(print.columns == 80 && print.lines == 60 && print.end_seconds == 30);
  CHECK(!print.skip_null_lines && print.new_line_at_end && !print.ascii_transparent && print.form_feed_anywhere);
  CHECK_EQ(profile.options_printer3270().connection.lu_names.at(0), "PRT1");
  CHECK(dynamic_cast<PrinterSession3270*>(profile.make_session().get()) != nullptr);
  // The page setup has priority.
  profile.print.page.columns = 100;
  CHECK_EQ(profile.host_print_options().columns, 100);
  CHECK_EQ(profile.host_print_options().lines, 60);

  // Only the values that changed go to the file.
  IniFile same(text);
  Profile::read(file).write(same);
  CHECK_EQ(same.text(), file.text());
  profile.host_print.join_seconds = 7;
  profile.host_print.new_line_at_end = false;
  profile.type = SessionType::Display3270;
  IniFile changed(text);
  profile.write(changed);
  CHECK_EQ(changed.get("printers", "ConcatenateTime", ""), "7");
  CHECK_EQ(changed.get("printers", "PRTOPT4", ""), "Y");
  CHECK(Profile::read(changed) == profile);
  // A new file.
  IniFile empty;
  profile.type = SessionType::Printer3270;
  profile.write(empty);
  CHECK(Profile::read(empty) == profile);
}

TEST(profile_of_a_5250_printer_session) {
  const std::string text =
      "[Profile]\nID=WS\nVersion=9\n[Communication]\nLink=telnet5250\nSession=5250\n[Telnet5250]\nHostName=h\n"
      "[5250]\nWorkStationID=PRT1\nHostPrintTransform=Y\nManufacturerModel=*HPII\nHostFont=Courier10\nPaperSource1=*A4\n"
      "EnvelopType=*DL\nPaperSource2=unknown\n[printers]\nAutoOrient=N\n[OpenPCOMM]\nSessionType=Printer\n";
  const IniFile file(text);
  CHECK_EQ(Profile::problem(file), "");
  CHECK(!Profile::problem(file, {.printer = false}).empty());
  Profile profile = Profile::read(file);
  CHECK(profile.type == SessionType::Printer5250 && !profile.host_print.auto_orient);
  const PrinterSession5250::Options options = profile.options_printer5250();
  CHECK_EQ(options.connection.device_names.at(0), "PRT1");
  const PrinterDevice& device = *options.connection.printer;
  CHECK(device.transform == true && device.paper_source1 == 4 && device.envelope == 13);
  CHECK(device.paper_source2 == PrinterDevice::kNone && device.ascii899 == false);
  // The name of a font is not useful for the host.
  CHECK_EQ(device.font + device.model + device.message_queue, "11*HPIIQSYSOPR");
  CHECK(dynamic_cast<PrinterSession5250*>(profile.make_session().get()) != nullptr);
  // Without Host Print Transform, the model is not necessary.
  profile.printer_device.transform = false;
  CHECK_EQ(profile.options_printer5250().connection.printer->model, "");
  CHECK(!profile.options_printer5250().connection.printer->paper_source1);

  // Only the values that changed go to the file.
  IniFile same(text);
  Profile::read(file).write(same);
  CHECK_EQ(same.text(), file.text());
  profile.printer_device.envelope = PrinterDevice::kOfModel;
  profile.printer_device.font = "87";
  profile.printer_device.custom_object = "MYWSCST";
  IniFile changed(text), empty;
  profile.write(changed);
  CHECK_EQ(changed.get("5250", "EnvelopType", ""), "*MFRTYPMDL");
  CHECK_EQ(changed.get("5250", "PaperSource2", ""), "unknown");
  CHECK(Profile::read(changed) == profile);
  profile.write(empty);
  CHECK(Profile::read(empty) == profile);
}
