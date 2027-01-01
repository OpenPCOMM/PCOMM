// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the functions that the automation objects and the C++ classes
// share.
#include "openpcomm/host_access.h"

#include "api_host.h"

using namespace openpcomm;
using namespace test;
using namespace std::chrono_literals;

namespace {

/// An emulator with one 3270 session, and a program that uses it.
struct LinkedSession : TestEmulator {
  LinkedSession() : session(add(TestSession::make_3270('A'))), link(*this, 1ull << 32) { link.select('A'); }
  TestSession& session;
  HostLink link;
};

/// Return the result of the error that a function gives, or Ok.
template <typename Function>
ApiResult error_of(Function function) {
  try {
    function();
  } catch (const HostAccessError& error) {
    CHECK(error.what()[0] != 0);
    return error.result();
  }
  return ApiResult::Ok;
}

constexpr const char* kReady = "f5 c3 11 40 40 1d 60 \"READY\"";

}  // namespace

TEST(a_link_has_one_session) {
  LinkedSession host;
  CHECK_EQ(host.link.session().letter, 'A');
  CHECK(error_of([&] { host.link.select('A'); }) == ApiResult::Ok);
  CHECK(error_of([&] { host.link.select('B'); }) == ApiResult::BadParameter);
  HostLink other(host, 2ull << 32);
  CHECK(error_of([&] { other.view(); }) == ApiResult::NoSession);
  CHECK(error_of([&] { other.select('B'); }) == ApiResult::NoSession);
  host.remove('A');
  CHECK(!host.link.session().permitted);
  CHECK(error_of([&] { host.link.view(); }) == ApiResult::Closed);
  host.active = false;
  CHECK(error_of([&] { host.link.view(); }) == ApiResult::NoEmulator);
}

TEST(a_program_finds_text) {
  LinkedSession host;
  const ApiView view = host.link.view();
  CHECK(text_of(view, 0, 6) == U" USER ");
  CHECK_EQ(text_of(view).size(), 1920u);
  CHECK_EQ(text_of(view, 1918, 10).size(), 2u);
  CHECK(text_of(view, HostArea{0, 1, 1, 4}) == U"USERPASS");
  CHECK_EQ(find_text(view, U"PASS", 0, false).value_or(-1), 81);
  CHECK_EQ(find_text(view, U"PASS", 81, false).value_or(-1), 81);
  CHECK(!find_text(view, U"PASS", 82, false));
  CHECK(!find_text(view, U"pass", 0, false));
  CHECK_EQ(find_text(view, U"pass", 0, false, true).value_or(-1), 81);
  CHECK_EQ(find_text(view, U"USER", 1919, true).value_or(-1), 1);
  CHECK(!find_text(view, U"PASS", 80, true));
  CHECK(has_text_at(view, U"user", 1, true));
  CHECK(!has_text_at(view, U"user", 1, false));
  CHECK(!has_text_at(view, U"user", -1, true));
}

TEST(a_description_finds_a_screen) {
  LinkedSession host;
  const ApiView view = host.link.view();
  const auto matches = [&view](auto add) {
    ScreenDescription screen;
    add(screen);
    return screen.matches(view);
  };
  using Screen = ScreenDescription;
  CHECK(matches([](Screen&) {}));
  CHECK(matches([](Screen& s) { s.set_cursor(1, 8); }));
  CHECK(!matches([](Screen& s) { s.set_cursor(1, 9); }));
  CHECK(!matches([](Screen& s) { s.set_cursor(0, 88); }));
  CHECK(matches([&](Screen& s) { s.set_fields(static_cast<int>(view.fields.size())); }));
  CHECK(!matches([](Screen& s) { s.set_fields(1); }));
  CHECK(matches([](Screen& s) { s.set_input_fields(2); }));
  CHECK(matches([](Screen& s) { s.add_text(U"PASS", 2, 2, false); }));
  CHECK(!matches([](Screen& s) { s.add_text(U"PASS", 1, 2, false); }));
  CHECK(matches([](Screen& s) { s.add_text(U"pass", 0, 0, true); }));
  CHECK(!matches([](Screen& s) { s.add_text(U"pass", 0, 0, false); }));
  CHECK(matches([](Screen& s) { s.add_text(U"PASS", HostArea{2, 1, 2, 10}, false); }));
  CHECK(!matches([](Screen& s) { s.add_text(U"PASS", HostArea{1, 1, 1, 80}, false); }));
  CHECK(matches([](Screen& s) { s.add_attribute('U', 1, 2, HostPlane::Text); }));
  CHECK(!matches([](Screen& s) { s.add_attribute('U', 1, 3, HostPlane::Text); }));
  CHECK(matches([&](Screen& s) { s.add_attribute(view.cells[0].attribute, 1, 1, HostPlane::Field); }));
  CHECK(matches([](Screen& s) { s.set_ready(true); }));
  // All marks must be correct.
  CHECK(!matches([](Screen& s) { s.set_cursor(1, 8), s.add_text(U"NO", 0, 0, false); }));
}

TEST(a_program_types_and_waits_for_the_host) {
  LinkedSession host;
  host.session.screens = {kReady};
  const auto ready = [](const ApiView& view) { return contains(text_of(view), U"READY", false); };
  host.link.send_keys("me[tab]secret[enter]");
  CHECK(host.link.wait(ready, 5000ms, true));
  CHECK(error_of([&] { host.link.send_keys("[no such key]"); }) == ApiResult::BadParameter);
  CHECK(!host.link.wait([](const ApiView&) { return false; }, 100ms));
  // A different part of the program ends the wait.
  host.on_sleep = [&] { host.link.cancel_waits(); };
  CHECK(!host.link.wait([](const ApiView&) { return false; }, std::nullopt));
}

TEST(a_program_writes_and_moves_the_cursor) {
  LinkedSession host;
  host.link.write("me", 7);
  CHECK(text_of(host.link.view(), 7, 3) == U"me ");
  host.link.point(87);
  CHECK_EQ(host.link.view().cursor, 87);
  CHECK(error_of([&] { host.link.write("me", 1); }) == ApiResult::Locked);
  CHECK(error_of([&] { host.link.point(1920); }) == ApiResult::BadPosition);
  host.link.connect(false);
  CHECK(!host.link.session().connected);
}

TEST(a_program_moves_a_file) {
  LinkedSession host;
  host.session.transfer_state = {ApiProgress::State::Complete, 5, "TRANS03 complete"};
  CHECK_EQ(host.link.transfer(true, "C:\\a b.txt", "A TEXT", "(ASCII CRLF"), 3);
  CHECK(host.session.transfer_command.find("a b.txt") != std::string::npos);
  CHECK(host.session.transfer_command.starts_with("send "));
  CHECK_EQ(transfer_code({ApiProgress::State::Failed, 0, "TRANS13 error"}), 13);
  CHECK_EQ(transfer_code({ApiProgress::State::Failed, 0, "INW0001"}), 101);
  CHECK_EQ(transfer_code({ApiProgress::State::NoFile, 0, ""}), 5);
  CHECK_EQ(transfer_code({ApiProgress::State::Cancelled, 0, ""}), 27);
}

TEST(a_program_starts_and_stops_sessions) {
  LinkedSession host;
  ApiClient& client = host.link.client();
  CHECK_EQ(start_session(client, "profile='my host.ws' connname=e winstate=min"), 'E');
  CHECK_EQ(host.log.back(), std::string("start my host.ws E 2"));
  CHECK_EQ(start_session(client, "PROFILE=x.ws"), 'Z');
  CHECK_EQ(host.log.back(), std::string("start x.ws Z 0"));
  for (const char* bad : {"", "CONNNAME=E", "PROFILE=x.ws CONNNAME=EE", "PROFILE=x.ws WINSTATE=BIG"}) {
    CHECK(error_of([&] { start_session(client, bad); }) == ApiResult::BadParameter);
  }
  CHECK(error_of([&] { start_session(client, "PROFILE=x"); }) == ApiResult::NotFound);
  stop_session(client, 'E', "saveprofile=no");
  CHECK_EQ(host.log.back(), std::string("stop E 2"));
  CHECK(error_of([&] { stop_session(client, 'E', ""); }) == ApiResult::Closed);
  CHECK(error_of([&] { stop_session(client, 'Z', "SAVEPROFILE=MAYBE"); }) == ApiResult::BadParameter);
}

TEST(a_watch_gives_events) {
  LinkedSession host;
  {
    HostWatch screen(host, 1ull << 32, 'A', ApiWatch::Update, kScreenChange);
    HostWatch keys(host, 1ull << 32, 'A', ApiWatch::Keys, 10);
    CHECK(!screen.next());
    host.session.show(kReady);
    host.service.changed(host.session, true);
    const auto event = screen.next();
    CHECK(event && (event->changes & kScreenChange) != 0);
    CHECK(!screen.next());
    CHECK(host.service.take_key(host.session, 'x'));
    const auto key = keys.next();
    CHECK(key && key->key == 'x');
    CHECK(host.service.take_key(host.session, api_key(Key::Enter)));
    CHECK_EQ(host_key_name(keys.next()->key), std::string("[enter]"));
  }
  // The watches stopped.
  CHECK(!host.service.take_key(host.session, 'x'));
  HostWatch screen(host, 1ull << 32, 'A', ApiWatch::Update, kScreenChange);
  host.remove('A');
  screen.next();
  CHECK(screen.ended());
}

TEST(the_emulator_can_use_a_session_that_does_not_permit_programs) {
  LinkedSession host;
  host.session.permit(false);
  const ApiRequest request{.operation = ApiOperation::Look, .client = 5, .session = 'A'};
  CHECK(host.service.answer(request).result != ApiResult::Ok);
  CHECK(host.service.answer(request, true).result == ApiResult::Ok);
}
