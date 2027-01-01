// SPDX-License-Identifier: AGPL-3.0-only
#include "web_session.h"

#include <memory>
#include <utility>

namespace openpcomm {

namespace {

/// The quantity of numbers for each cell. Refer to WebSession::cells().
constexpr std::size_t kCellNumbers = 5;

/// Return the look of a cell, without its colors, as one number.
std::uint32_t pack_look(const DisplayCell& cell) {
  return cell.reverse | cell.underline << 1 | cell.blink << 2 | cell.intense << 3 | cell.separator << 4 |
         cell.bold << 5 | cell.italic << 6 | cell.wide << 7;
}

/// Return the name of a cause, for the page.
const char* name_of(Inhibit inhibit) {
  switch (inhibit) {
    case Inhibit::None: return "";
    case Inhibit::NotConnected: return "NotConnected";
    case Inhibit::Wait: return "Wait";
    case Inhibit::System: return "System";
    case Inhibit::ProtectedField: return "ProtectedField";
    case Inhibit::NumericOnly: return "NumericOnly";
    case Inhibit::FieldFull: return "FieldFull";
    case Inhibit::WrongSet: return "WrongSet";
    case Inhibit::NotSupported: return "NotSupported";
    case Inhibit::Hold: return "Hold";
    case Inhibit::OperatorError: return "OperatorError";
  }
  return "";
}

/// Return the letters that the OIA shows for the owner of the screen.
const char* owner_text(const OperatorInfo& info) {
  switch (info.owner) {
    case OperatorInfo::Owner::None: return "";
    case OperatorInfo::Owner::Text: return "N";
    case OperatorInfo::Owner::Application: return info.enhanced ? "EA" : "TA";
    case OperatorInfo::Owner::ControlPoint: return "ES";
  }
  return "";
}

/// Return the name of a connection state, for the page.
const char* name_of(LinkState state) {
  switch (state) {
    case LinkState::Closed: return "closed";
    case LinkState::Connecting: return "connecting";
    case LinkState::Open: return "open";
    case LinkState::Failed: return "failed";
  }
  return "";
}

}  // namespace

WebSession::WebSession(const std::string& profile, emscripten::val socket)
    : WebSession(Profile::read(IniFile(profile)), new WebLink(std::move(socket))) {}

WebSession::WebSession(const Profile& profile, WebLink* link)
    : link_(link), connection_(std::unique_ptr<Link>(link), profile.make_session(), profile.auto_reconnect) {
  session().set_keep_alive(profile.keep_alive);
}

bool WebSession::key(const std::string& name) {
  const auto key = key_from_name(name);
  if (key) {
    session().key(*key);
  }
  return key.has_value();
}

void WebSession::mouse(int button, int action, bool shift, int position) {
  using Button = MouseEvent::Button;
  session().mouse({.button = button == 0 ? Button::Left : button == 1 ? Button::Middle : Button::Right,
                   .action = static_cast<MouseEvent::Action>(action),
                   .shift = shift,
                   .position = session().screen().shown(position)});
}

emscripten::val WebSession::update() {
  emscripten::val changed = emscripten::val::array();
  int last = -1;
  const auto runs = image_.update(session().screen());
  const int columns = image_.columns();
  cells_.resize(static_cast<std::size_t>(image_.rows()) * columns * kCellNumbers);
  for (const CellRun& run : runs) {
    for (int column = run.column; column < run.column + run.length; ++column) {
      const DisplayCell& cell = image_.at(run.row, column);
      std::uint32_t* out = &cells_[(static_cast<std::size_t>(run.row) * columns + column) * kCellNumbers];
      out[0] = cell.character;
      out[1] = pack_look(cell);
      out[2] = static_cast<std::uint32_t>(cell.foreground);
      out[3] = static_cast<std::uint32_t>(cell.background);
      out[4] = cell.picture;
    }
    if (run.row != last) {
      last = run.row;
      changed.call<void>("push", last);
    }
  }
  return changed;
}

emscripten::val WebSession::cells() const {
  return emscripten::val(emscripten::typed_memory_view(cells_.size(), cells_.data()));
}

emscripten::val WebSession::graphics(int position, int count) const {
  const CellPicture picture = session().screen().pictures(position, count);
  const auto* const pixels = reinterpret_cast<const std::uint32_t*>(picture.pixels.data());
  emscripten::val out = emscripten::val::object();
  out.set("columns", picture.columns);
  out.set("rows", picture.rows);
  // The page gets a copy, because the picture ends here.
  out.set("pixels", emscripten::val(emscripten::typed_memory_view(picture.pixels.size(), pixels)).call<emscripten::val>("slice"));
  return out;
}

emscripten::val WebSession::info() const {
  const OperatorInfo info = session().info();
  emscripten::val out = emscripten::val::object();
  out.set("state", std::string(name_of(connection_.state())));
  out.set("wanted", connection_.wanted());
  out.set("error", connection_.error());
  out.set("inhibit", std::string(name_of(info.inhibit)));
  out.set("errorCode", info.error_code);
  out.set("owner", std::string(owner_text(info)));
  out.set("insert", info.insert);
  out.set("messageWaiting", info.message_waiting);
  out.set("systemRequest", info.system_request);
  out.set("row", info.row);
  out.set("column", info.column);
  out.set("luName", info.lu_name);
  out.set("is5250", session().keyboard() == KeyboardType::Keyboard5250);
  return out;
}

}  // namespace openpcomm
