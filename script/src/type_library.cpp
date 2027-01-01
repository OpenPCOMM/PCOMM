// SPDX-License-Identifier: AGPL-3.0-only
// The description of the objects for programs that read a type library, for
// example the editor of Office.
#include <algorithm>
#include <cstdio>

#include "openpcomm/script.h"

namespace openpcomm {

namespace {

/// A host without sessions. It is sufficient to read the members.
class NoHost : public ScriptHost {
 public:
  std::optional<Bytes> call(const Bytes&) override { return std::nullopt; }
  void sleep(std::chrono::milliseconds) override {}
  Clock::time_point now() override { return {}; }
  std::uint64_t new_client() override { return 1; }
};

/// Return the parts of a text that have a comma between them.
std::vector<std::string_view> split(std::string_view text) {
  std::vector<std::string_view> out;
  while (!text.empty()) {
    const std::size_t end = std::min(text.find(", "), text.size());
    out.push_back(text.substr(0, end));
    text.remove_prefix(std::min(end + 2, text.size()));
  }
  return out;
}

/// Return the name of a parameter of a member without the other characters.
std::string_view plain_name(std::string_view text) {
  const std::size_t first = text.find_first_not_of("[&");
  return text.substr(first, text.find_last_not_of(']') - first + 1);
}

/// Return the parameters of a member.
std::string member_parameters(std::string_view names) {
  std::string out;
  for (const std::string_view name : split(names)) {
    const bool is_optional = name.starts_with('['), changes = name.find('&') != std::string_view::npos;
    out += out.empty() ? "" : ", ";
    out += changes ? "[in, out" : "[in";
    out += is_optional ? ", optional] " : "] ";
    out += changes ? "VARIANT* " : "VARIANT ";
    out += plain_name(name);
  }
  return out;
}

/// Return the parameters of an event.
std::string event_parameters(const ScriptEventType& event) {
  std::string out;
  const auto types = split(event.parameters);
  for (std::size_t i = 0; i < types.size(); ++i) {
    out += (i == 0 ? "" : ", ") + std::string(event.changes(i) ? "[in, out] " : "[in] ") + std::string(types[i]);
  }
  return out;
}

/// Return the lines for one member.
/// @param number  The number of the member. The member Item has the number 0,
///                because a program can omit its name.
std::string member_lines(const ScriptMember& member, std::size_t number) {
  const std::string name(member.name), id = "    [id(" + std::to_string(name == "Item" ? 0 : number);
  if (!member.is_property) {
    return id + ")] VARIANT " + name + "(" + member_parameters(member.parameters) + ");\n";
  }
  std::string out = id + "), propget] VARIANT " + name + "();\n";
  if (member.is_writable) {
    out += id + "), propput] void " + name + "([in] VARIANT Value);\n";
  }
  return out;
}

/// Return an ID without the braces.
std::string plain_id(std::string_view name, ScriptId id) {
  const std::string out = script_id(name, id);
  return out.substr(1, out.size() - 2);
}

}  // namespace

bool ScriptEventType::changes(std::size_t index) const {
  const auto types = split(parameters);
  return index < types.size() && types[index].find("BOOL*") != std::string_view::npos;
}

std::vector<std::string_view> ScriptMember::parameter_names() const {
  auto out = split(parameters);
  std::ranges::transform(out, out.begin(), plain_name);
  return out;
}

std::string script_id(std::string_view name, ScriptId id) {
  // The number of a class depends on its place in the list, thus the order of
  // the list cannot change.
  const auto names = script_class_names();
  const auto index = name.empty() ? 0 : std::ranges::find(names, name) - names.begin() + 1;
  char out[40];
  std::snprintf(out, sizeof out, "{e36b19%x%x-c2ac-41e5-ac5d-8d4d27b8bdff}", static_cast<unsigned>(index),
                static_cast<unsigned>(id));
  return out;
}

std::string make_idl() {
  std::string out =
      "// SPDX-License-Identifier: AGPL-3.0-only\n"
      "// The program script-idl makes this file from the objects in script/.\n\n"
      "import \"oaidl.idl\";\n\n"
      "[uuid(" + plain_id({}, ScriptId::Class) + "), version(1.0), helpstring(\"OpenPCOMM automation objects\")]\n"
      "library OpenPCOMM {\n  importlib(\"stdole2.tlb\");\n";
  NoHost host;
  for (const std::string_view class_name : script_class_names()) {
    const std::string name(class_name);
    const auto object = make_script_object(host, name);
    out += "\n  [uuid(" + plain_id(name, ScriptId::Members) + ")]\n  dispinterface I" + name +
           " {\n    properties:\n    methods:\n";
    std::size_t number = 0;
    for (const ScriptMember& member : object->members()) {
      out += member_lines(member, ++number);
    }
    if (object->find("Item")) {
      out += "    [id(-4), restricted, propget] IUnknown* _NewEnum();\n";
    }
    out += "  };\n";
    const auto events = object->events();
    if (!events.empty()) {
      out += "  [uuid(" + plain_id(name, ScriptId::Events) + ")]\n  dispinterface " + name +
             "Events {\n    properties:\n    methods:\n";
      number = 0;
      for (const ScriptEventType& event : events) {
        out += "    [id(" + std::to_string(++number) + ")] void " + std::string(event.name) + "(" +
               event_parameters(event) + ");\n";
      }
      out += "  };\n";
    }
    out += "  [uuid(" + plain_id(name, ScriptId::Class) + ")]\n  coclass " + name + " {\n    [default] dispinterface I" +
           name + ";\n" + (events.empty() ? "" : "    [default, source] dispinterface " + name + "Events;\n") + "  };\n";
  }
  return out + "};\n";
}

}  // namespace openpcomm
