// SPDX-License-Identifier: AGPL-3.0-only
// The objects for the screen: its text, its fields and its information line,
// and the objects that find a screen.
#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <utility>

#include "session_part.h"

namespace openpcomm {

namespace {

using ObjectPointer = std::shared_ptr<ScriptObject>;

/// Read a byte of a plane: a number, or hexadecimal digits with or without
/// an h.
/// @param index     The number of the argument.
/// @param fallback  The value if the script does not give it.
std::uint8_t plane_byte(const ScriptCall& call, std::size_t index, int fallback) {
  int value = call.number(index, fallback);
  if (call.has(index) && std::holds_alternative<std::string>(call.arguments[index])) {
    const std::string text = call.text(index);
    value = fallback;
    std::from_chars(text.data(), text.data() + text.size(), value, 16);
  }
  return static_cast<std::uint8_t>(value);
}

/// Read the number of a plane.
HostPlane plane_of(const ScriptCall& call, std::size_t index) {
  const int plane = call.number(index, static_cast<int>(HostPlane::Field));
  if (plane < 0 || plane > static_cast<int>(HostPlane::ExtendedField)) {
    throw HostAccessError(ApiResult::BadParameter, "The number of the plane is not correct.");
  }
  return static_cast<HostPlane>(plane);
}

/// Return an argument as an object.
/// @tparam Object  The class of the object.
template <typename Object>
std::shared_ptr<Object> object_of(const ScriptCall& call, std::size_t index) {
  std::shared_ptr<Object> out;
  if (call.has(index)) {
    if (const auto* object = std::get_if<ObjectPointer>(&call.arguments[index])) {
      out = std::dynamic_pointer_cast<Object>(*object);
    }
  }
  if (!out) {
    throw HostAccessError(ApiResult::BadParameter, "This object is not of the correct type.");
  }
  return out;
}

// ---------------------------------------------------------------------------
// The fields

/// The screen at the time of the last Refresh.
using Picture = std::shared_ptr<const ApiView>;

/// One field of autECLFieldList.
class Field : public ScriptObject {
 public:
  /// @param index  The number of the field in the picture.
  Field(std::shared_ptr<ScriptLink> link, Picture picture, int index)
      : link_(std::move(link)), picture_(std::move(picture)), field_(picture_->fields[static_cast<std::size_t>(index)]) {}

  std::string_view name() const override { return "autECLField"; }
  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        property<&Field::start_row>("StartRow"),
        property<&Field::start_column>("StartCol"),
        property<&Field::end_row>("EndRow"),
        property<&Field::end_column>("EndCol"),
        property<&Field::length>("Length"),
        property<&Field::flag<&ApiField::modified>>("Modified"),
        property<&Field::flag<&ApiField::is_protected>>("Protected"),
        property<&Field::flag<&ApiField::numeric>>("Numeric"),
        property<&Field::flag<&ApiField::bright>>("HighIntensity"),
        property<&Field::flag<&ApiField::pen>>("PenDetectable"),
        property<&Field::display>("Display"),
        method<&Field::get_text>("GetText"),
        method<&Field::set_text>("SetText", "Text"),
    };
    return kList;
  }

 private:
  /// Return the last position. A field can continue at the top of the screen.
  int end() const { return (field_.start + std::max(field_.length, 1) - 1) % picture_->size(); }
  ScriptValue start_row(ScriptCall&) { return field_.start / picture_->columns() + 1; }
  ScriptValue start_column(ScriptCall&) { return field_.start % picture_->columns() + 1; }
  ScriptValue end_row(ScriptCall&) { return end() / picture_->columns() + 1; }
  ScriptValue end_column(ScriptCall&) { return end() % picture_->columns() + 1; }
  ScriptValue length(ScriptCall&) { return field_.length; }
  template <bool ApiField::*kFlag>
  ScriptValue flag(ScriptCall&) { return field_.*kFlag; }
  ScriptValue display(ScriptCall&) { return !field_.hidden; }
  ScriptValue get_text(ScriptCall&) {
    const int first = std::min(field_.length, picture_->size() - field_.start);
    return to_text(text_of(*picture_, field_.start, first) + text_of(*picture_, 0, field_.length - first));
  }
  ScriptValue set_text(ScriptCall& call) { return link_->fill(characters_of(call.text(0)), field_.start, field_.length), ScriptValue(); }

  std::shared_ptr<ScriptLink> link_;
  Picture picture_;
  ApiField field_;
};

class FieldList : public ScriptObject {
 public:
  explicit FieldList(std::shared_ptr<ScriptLink> link) : link_(std::move(link)) {}

  std::string_view name() const override { return "autECLFieldList"; }
  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        property<&FieldList::count>("Count"),
        method<&FieldList::item>("Item", "Index"),
        method<&FieldList::refresh>("Refresh", "[Plane]"),
        method<&FieldList::find_place>("FindFieldByRowCol", "Row, Column"),
        method<&FieldList::find_by_text>("FindFieldByText", "Text, [Direction], [Row], [Column]"),
    };
    return kList;
  }

 private:
  ScriptValue refresh(ScriptCall&) {
    picture_ = std::make_shared<const ApiView>(link_->view());
    return {};
  }
  ScriptValue count(ScriptCall&) { return static_cast<int>(picture_->fields.size()); }
  /// Return a field, or no object for a number below 0.
  ScriptValue make(int index) {
    return index < 0 ? ObjectPointer() : std::make_shared<Field>(link_, picture_, index);
  }
  ScriptValue item(ScriptCall& call) {
    const int index = call.number(0);
    if (index < 1 || index > static_cast<int>(picture_->fields.size())) {
      throw HostAccessError(ApiResult::BadParameter, "There is no field with this number.");
    }
    return make(index - 1);
  }
  ScriptValue find_place(ScriptCall& call) {
    const auto place = position_of(*picture_, call.number(0), call.number(1));
    return make(place ? picture_->field_at(*place) : -1);
  }
  ScriptValue find_by_text(ScriptCall& call) {
    const bool back = call.number(1, 1) == 2;
    const auto start = position_of(*picture_, call.number(2), call.number(3));
    const auto place = find_text(*picture_, characters_of(call.text(0)), start.value_or(back ? picture_->size() : 0), back);
    return make(place ? picture_->field_at(*place) : -1);
  }

  std::shared_ptr<ScriptLink> link_;
  Picture picture_ = std::make_shared<const ApiView>();
};

// ---------------------------------------------------------------------------
// The description of a screen

class ScreenDescriptionObject : public ScriptObject {
 public:
  std::string_view name() const override { return "autECLScreenDesc"; }
  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        method<&ScreenDescriptionObject::add_attribute>("AddAttrib", "Value, Row, Column, [Plane]"),
        method<&ScreenDescriptionObject::add_cursor>("AddCursorPos", "Row, Column"),
        method<&ScreenDescriptionObject::add_fields>("AddNumFields", "Count"),
        method<&ScreenDescriptionObject::add_inputs>("AddNumInputFields", "Count"),
        method<&ScreenDescriptionObject::add_inhibit>("AddOIAInhibitStatus", "Type"),
        method<&ScreenDescriptionObject::add_text>("AddString", "Text, [Row], [Column], [CaseSensitive]"),
        method<&ScreenDescriptionObject::add_rectangle>("AddStringInRect", "Text, Top, Left, Bottom, Right, [CaseSensitive]"),
        method<&ScreenDescriptionObject::clear>("Clear"),
    };
    return kList;
  }

  ScreenDescription description;

 private:
  ScriptValue add_attribute(ScriptCall& call) {
    description.add_attribute(plane_byte(call, 0, 0), call.number(1), call.number(2), plane_of(call, 3));
    return {};
  }
  ScriptValue add_cursor(ScriptCall& call) { return description.set_cursor(call.number(0), call.number(1)), ScriptValue(); }
  ScriptValue add_fields(ScriptCall& call) { return description.set_fields(call.number(0)), ScriptValue(); }
  ScriptValue add_inputs(ScriptCall& call) { return description.set_input_fields(call.number(0)), ScriptValue(); }
  ScriptValue add_inhibit(ScriptCall& call) { return description.set_ready(call.number(0) == 1), ScriptValue(); }
  ScriptValue add_text(ScriptCall& call) {
    description.add_text(characters_of(call.text(0)), call.number(1), call.number(2), call.has(3) && !call.flag(3));
    return {};
  }
  ScriptValue add_rectangle(ScriptCall& call) {
    description.add_text(characters_of(call.text(0)),
                         HostArea{call.number(1), call.number(2), call.number(3), call.number(4)},
                         call.has(5) && !call.flag(5));
    return {};
  }
  ScriptValue clear(ScriptCall&) { return description.clear(), ScriptValue(); }
};

// ---------------------------------------------------------------------------
// The screen

class PresentationSpace : public SessionPart {
 public:
  explicit PresentationSpace(std::shared_ptr<ScriptLink> link)
      : SessionPart(std::move(link)), fields_(std::make_shared<FieldList>(link_)) {}

  std::string_view name() const override { return "autECLPS"; }
  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_events(with_base({
        property<&PresentationSpace::fields>("autECLFieldList"),
        property<&PresentationSpace::rows>("NumRows"),
        property<&PresentationSpace::columns>("NumCols"),
        property<&PresentationSpace::cursor_row>("CursorPosRow"),
        property<&PresentationSpace::cursor_column>("CursorPosCol"),
        method<&PresentationSpace::set_cursor>("SetCursorPos", "Row, Column"),
        method<&PresentationSpace::send_keys>("SendKeys", "Text, [Row], [Column]"),
        method<&PresentationSpace::set_text>("SetText", "Text, [Row], [Column]"),
        method<&PresentationSpace::get_text>("GetText", "[Row], [Column], [Length]"),
        method<&PresentationSpace::get_rectangle>("GetTextRect", "Top, Left, Bottom, Right"),
        method<&PresentationSpace::search>("SearchText", "Text, [Direction], [&Row], [&Column]"),
        method<&PresentationSpace::start_macro>("StartMacro", "Name"),
        method<&PresentationSpace::wait_time>("Wait", "Time"),
        method<&PresentationSpace::cancel_waits>("CancelWaits"),
        method<&PresentationSpace::wait_cursor<false>>("WaitForCursor", "Row, Column, [Time], [WaitForInput]"),
        method<&PresentationSpace::wait_cursor<true>>("WaitWhileCursor", "Row, Column, [Time], [WaitForInput]"),
        method<&PresentationSpace::wait_text<false>>("WaitForString", "Text, [Row], [Column], [Time], [WaitForInput], [CaseSensitive]"),
        method<&PresentationSpace::wait_text<true>>("WaitWhileString", "Text, [Row], [Column], [Time], [WaitForInput], [CaseSensitive]"),
        method<&PresentationSpace::wait_rectangle<false>>("WaitForStringInRect", "Text, Top, Left, Bottom, Right, [Time], [WaitForInput], [CaseSensitive]"),
        method<&PresentationSpace::wait_rectangle<true>>("WaitWhileStringInRect", "Text, Top, Left, Bottom, Right, [Time], [WaitForInput], [CaseSensitive]"),
        method<&PresentationSpace::wait_attribute<false>>("WaitForAttrib", "Row, Column, Value, [Mask], [Plane], [Time], [WaitForInput]"),
        method<&PresentationSpace::wait_attribute<true>>("WaitWhileAttrib", "Row, Column, Value, [Mask], [Plane], [Time], [WaitForInput]"),
        method<&PresentationSpace::wait_screen<false>>("WaitForScreen", "Screen, [Time]"),
        method<&PresentationSpace::wait_screen<true>>("WaitWhileScreen", "Screen, [Time]"),
        method<&PresentationSpace::watch_screen>("RegisterPSEvent"),
        method<&PresentationSpace::end_screen>("UnregisterPSEvent"),
        method<&PresentationSpace::watch_keys>("RegisterKeyEvent"),
        method<&PresentationSpace::end_keys>("UnregisterKeyEvent"),
    }));
    return list;
  }
  std::span<const ScriptEventType> events() const override {
    static constexpr ScriptEventType kNames[] = {
        kCommunicationEvent, {"NotifyCommError"}, stop_event("NotifyCommStop"),
        {"NotifyPSEvent"}, {"NotifyPSError"}, stop_event("NotifyPSStop"),
        {"NotifyKeyEvent", "BSTR KeyType, BSTR KeyString, VARIANT_BOOL* PassItOn"}, {"NotifyKeyError"},
        stop_event("NotifyKeyStop")};
    return kNames;
  }

 private:
  static constexpr WatchKind kScreen = {"NotifyPSEvent", "NotifyPSError", "NotifyPSStop", ApiWatch::Update};
  static constexpr WatchKind kKeys = {"NotifyKeyEvent", "NotifyKeyError", "NotifyKeyStop", ApiWatch::Keys};

  ScriptValue watch_screen(ScriptCall&) { return start_watch(kScreen, kScreenChange), ScriptValue(); }
  ScriptValue end_screen(ScriptCall&) { return stop_watch(kScreen), ScriptValue(); }
  ScriptValue watch_keys(ScriptCall&) {
    constexpr int kMostKeys = 1000;
    return start_watch(kKeys, kMostKeys), ScriptValue();
  }
  ScriptValue end_keys(ScriptCall&) { return stop_watch(kKeys), ScriptValue(); }

  ScriptValue fields(ScriptCall&) { return ObjectPointer(fields_); }
  ScriptValue rows(ScriptCall&) { return view().rows(); }
  ScriptValue columns(ScriptCall&) { return view().columns(); }
  ScriptValue cursor_row(ScriptCall&) {
    const ApiView now = view();
    return now.cursor / now.columns() + 1;
  }
  ScriptValue cursor_column(ScriptCall&) {
    const ApiView now = view();
    return now.cursor % now.columns() + 1;
  }

  /// Return the position in two arguments.
  /// @param index     The number of the argument with the row.
  /// @param fallback  The position if the script does not give one.
  static int place(const ApiView& now, const ScriptCall& call, std::size_t index, int fallback) {
    if (!call.has(index)) {
      return fallback;
    }
    const auto out = position_of(now, call.number(index), call.number(index + 1));
    return out ? *out : throw bad_place();
  }

  ScriptValue set_cursor(ScriptCall& call) { return link_->point(place(view(), call, 0, -1)), ScriptValue(); }
  ScriptValue send_keys(ScriptCall& call) {
    if (call.has(1)) {
      link_->point(place(view(), call, 1, 0));
    }
    return openpcomm::send_keys(*link_, call.text(0)), ScriptValue();
  }
  ScriptValue set_text(ScriptCall& call) {
    const ApiView now = view();
    return link_->write(call.text(0), place(now, call, 1, now.cursor)), ScriptValue();
  }
  ScriptValue get_text(ScriptCall& call) {
    const ApiView now = view();
    return to_text(text_of(now, place(now, call, 0, 0), call.number(2, now.size())));
  }

  /// Return the rectangle between two corners in four arguments.
  /// @param index  The number of the first argument.
  static HostArea area(const ApiView& now, const ScriptCall& call, std::size_t index) {
    const auto number = [&](std::size_t at, int last) { return std::clamp(call.number(at), 1, last) - 1; };
    HostArea out{number(index, now.rows()), number(index + 1, now.columns()), number(index + 2, now.rows()),
                 number(index + 3, now.columns())};
    if (out.top > out.bottom) {
      std::swap(out.top, out.bottom);
    }
    if (out.left > out.right) {
      std::swap(out.left, out.right);
    }
    return out;
  }
  ScriptValue get_rectangle(ScriptCall& call) {
    const ApiView now = view();
    return to_text(text_of(now, area(now, call, 0)));
  }

  /// Find a text. The arguments are the text, the direction, the row and the
  /// column. The direction 2 goes back from the place.
  ScriptValue search(ScriptCall& call) {
    call.arguments.resize(4);
    const ApiView now = view();
    const bool back = call.number(1, 1) == 2;
    const auto start = position_of(now, call.number(2), call.number(3));
    const auto found = find_text(now, characters_of(call.text(0)), start.value_or(back ? now.size() : 0), back);
    if (!found) {
      return false;
    }
    call.arguments[2] = *found / now.columns() + 1;
    call.arguments[3] = *found % now.columns() + 1;
    call.outputs = {2, 3};
    return true;
  }

  ScriptValue start_macro(ScriptCall& call) { return play_macro(*link_, call.text(0)), ScriptValue(); }
  ScriptValue wait_time(ScriptCall& call) {
    return wait(call, 0, -1, [](const ApiView&) { return false; }), ScriptValue();
  }

  template <bool kWhile>
  ScriptValue wait_cursor(ScriptCall& call) {
    return wait(call, 2, 3, [&](const ApiView& now) {
      return (position_of(now, call.number(0), call.number(1)) == now.cursor) != kWhile;
    });
  }
  template <bool kWhile>
  ScriptValue wait_text(ScriptCall& call) {
    const bool any_case = !call.flag(5);
    return wait(call, 3, 4, [&, wanted = characters_of(call.text(0)), any_case](const ApiView& now) {
      const auto at = position_of(now, call.number(1), call.number(2));
      return (at ? has_text_at(now, wanted, *at, any_case) : contains(text_of(now), wanted, any_case)) != kWhile;
    });
  }
  template <bool kWhile>
  ScriptValue wait_rectangle(ScriptCall& call) {
    const bool any_case = !call.flag(7);
    return wait(call, 5, 6, [&, wanted = characters_of(call.text(0)), any_case](const ApiView& now) {
      return contains(text_of(now, area(now, call, 1)), wanted, any_case) != kWhile;
    });
  }
  template <bool kWhile>
  ScriptValue wait_attribute(ScriptCall& call) {
    const std::uint8_t wanted = plane_byte(call, 2, 0), mask = plane_byte(call, 3, 0xff);
    const HostPlane plane = plane_of(call, 4);
    return wait(call, 5, 6, [&](const ApiView& now) {
      return has_code(now, position_of(now, call.number(0), call.number(1)).value_or(-1), wanted, mask, plane) != kWhile;
    });
  }
  template <bool kWhile>
  ScriptValue wait_screen(ScriptCall& call) {
    const auto wanted = object_of<ScreenDescriptionObject>(call, 0);
    return wait(call, 1, -1, [&](const ApiView& now) { return wanted->description.matches(now) != kWhile; });
  }

  std::shared_ptr<FieldList> fields_;
};

// ---------------------------------------------------------------------------
// The operator information area

class InformationArea : public SessionPart {
 public:
  using SessionPart::SessionPart;

  std::string_view name() const override { return "autECLOIA"; }
  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_events(with_base({
        property<&InformationArea::inhibited>("InputInhibited"),
        property<&InformationArea::insert>("InsertMode"),
        property<&InformationArea::message>("MessageWaiting"),
        property<&InformationArea::communication_error>("CommErrorReminder"),
        property<&InformationArea::numeric>("Numeric"),
        property<&InformationArea::alphanumeric>("Alphanumeric"),
        property<&InformationArea::key_lock<1>>("CapsLock"),
        property<&InformationArea::key_lock<2>>("NumLock"),
        property<&InformationArea::key_lock<4>>("UpperShift"),
        property<&InformationArea::no>("APL"),
        property<&InformationArea::no>("Katakana"),
        property<&InformationArea::no>("Hiragana"),
        property<&InformationArea::no>("DBCS"),
        method<&InformationArea::wait_application>("WaitForAppAvailable", "[Time]"),
        method<&InformationArea::wait_system>("WaitForSystemAvailable", "[Time]"),
        method<&InformationArea::wait_input>("WaitForInputReady", "[Time]"),
        method<&InformationArea::wait_transition>("WaitForTransition", "[Index], [Time]"),
        method<&InformationArea::cancel_waits>("CancelWaits"),
    }));
    return list;
  }

 private:
  ScriptValue inhibited(ScriptCall&) { return static_cast<int>(inhibit_of(view().info)); }
  ScriptValue insert(ScriptCall&) { return view().info.insert; }
  ScriptValue message(ScriptCall&) { return view().info.message_waiting; }
  ScriptValue communication_error(ScriptCall&) { return view().info.inhibit == Inhibit::NotConnected; }
  ScriptValue numeric(ScriptCall&) { return is_numeric(view()); }
  ScriptValue alphanumeric(ScriptCall&) { return !is_numeric(view()); }
  template <int kBit>
  ScriptValue key_lock(ScriptCall&) { return (link_->session().key_locks & kBit) != 0; }
  ScriptValue no(ScriptCall&) { return link_->session().letter == 0; }

  ScriptValue wait_application(ScriptCall& call) { return wait(call, 0, -1, is_application_ready); }
  ScriptValue wait_system(ScriptCall& call) {
    return wait(call, 0, -1, [](const ApiView& now) { return now.info.inhibit != Inhibit::NotConnected; });
  }
  ScriptValue wait_input(ScriptCall& call) {
    return wait(call, 0, -1, [](const ApiView& now) { return now.info.inhibit == Inhibit::None; });
  }
  /// Wait for a change of the sign for the keyboard. The position in the
  /// first argument has no effect.
  ScriptValue wait_transition(ScriptCall& call) {
    std::optional<Inhibit> first;
    return wait(call, 1, -1, [&first](const ApiView& now) {
      first = first.value_or(now.info.inhibit);
      return now.info.inhibit != *first;
    });
  }
};

// ---------------------------------------------------------------------------
// The object that looks for screens

class ScreenRecognition : public ScriptObject {
 public:
  std::string_view name() const override { return "autECLScreenReco"; }
  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        method<&ScreenRecognition::add_space>("AddPS", "Space"),
        method<&ScreenRecognition::remove_space>("RemovePS", "Space"),
        method<&ScreenRecognition::add_screen>("RegisterScreen", "Screen"),
        method<&ScreenRecognition::remove_screen>("UnregisterScreen", "Screen"),
        method<&ScreenRecognition::is_match>("IsMatch", "Space, Screen"),
    };
    return kList;
  }
  std::span<const ScriptEventType> events() const override {
    static constexpr ScriptEventType kNames[] = {{"NotifyRecoEvent", "IDispatch* Screen, IDispatch* Space"},
                                                 {"NotifyRecoError"}, stop_event("NotifyRecoStop")};
    return kNames;
  }

  void poll(const std::function<void(ScriptEvent&)>& fire) override {
    const auto [spaces, screens] = [this] {
      const std::lock_guard lock(mutex_);
      return std::pair(spaces_, screens_);
    }();
    for (const auto& space : spaces) {
      try {
        const ApiView now = space->view();
        for (const auto& screen : screens) {
          const bool matches = screen->description.matches(now);
          // Only a new screen is an event.
          if (std::exchange(found_[{space.get(), screen.get()}], matches) != matches && matches) {
            ScriptEvent event{"NotifyRecoEvent", {{ObjectPointer(screen), ObjectPointer(space)}, {}, false}};
            fire(event);
          }
        }
      } catch (const HostAccessError&) {
        // The session stopped.
        remove(spaces_, space);
        ScriptEvent event{"NotifyRecoStop", {{0}, {}, false}};
        fire(event);
      }
    }
  }

 private:
  using Space = std::shared_ptr<PresentationSpace>;
  using Screen = std::shared_ptr<ScreenDescriptionObject>;

  /// Add an object to a list, if it is not there.
  template <typename T>
  void add(std::vector<T>& list, const T& item) {
    const std::lock_guard lock(mutex_);
    if (std::ranges::count(list, item) == 0) {
      list.push_back(item);
    }
  }
  /// Remove an object from a list. An object that the script adds again is
  /// new.
  template <typename T>
  void remove(std::vector<T>& list, const T& item) {
    const std::lock_guard lock(mutex_);
    std::erase(list, item);
  }

  ScriptValue add_space(ScriptCall& call) { return add(spaces_, object_of<PresentationSpace>(call, 0)), ScriptValue(); }
  ScriptValue remove_space(ScriptCall& call) { return remove(spaces_, object_of<PresentationSpace>(call, 0)), ScriptValue(); }
  ScriptValue add_screen(ScriptCall& call) { return add(screens_, object_of<ScreenDescriptionObject>(call, 0)), ScriptValue(); }
  ScriptValue remove_screen(ScriptCall& call) { return remove(screens_, object_of<ScreenDescriptionObject>(call, 0)), ScriptValue(); }
  ScriptValue is_match(ScriptCall& call) {
    return object_of<ScreenDescriptionObject>(call, 1)->description.matches(object_of<PresentationSpace>(call, 0)->view());
  }

  std::mutex mutex_;  ///< For the two lists. The events come from a different thread.
  std::vector<Space> spaces_;
  std::vector<Screen> screens_;
  std::map<std::pair<const void*, const void*>, bool> found_;  ///< Only poll() uses it.
};

}  // namespace

std::shared_ptr<ScriptObject> make_presentation_space(std::shared_ptr<ScriptLink> link) {
  return std::make_shared<PresentationSpace>(std::move(link));
}
std::shared_ptr<ScriptObject> make_information_area(std::shared_ptr<ScriptLink> link) {
  return std::make_shared<InformationArea>(std::move(link));
}
std::shared_ptr<ScriptObject> make_screen_description() { return std::make_shared<ScreenDescriptionObject>(); }
std::shared_ptr<ScriptObject> make_screen_recognition() { return std::make_shared<ScreenRecognition>(); }

}  // namespace openpcomm
