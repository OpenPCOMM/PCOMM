// SPDX-License-Identifier: AGPL-3.0-only
// Connects the script objects to Lua. This project compiles Lua as C++, thus
// a Lua error is an exception, and the destructors operate.
#include <memory>

#include "openpcomm/script.h"

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

namespace openpcomm {

namespace {

constexpr const char* kObjectType = "OpenPCOMM object";
using ObjectPointer = std::shared_ptr<ScriptObject>;

/// Return the program for a Lua state.
ScriptHost& host_of(lua_State* lua) { return **static_cast<ScriptHost**>(lua_getextraspace(lua)); }

/// Stop the script if the user wants it. Lua calls this after some steps.
void check_stop(lua_State* lua, lua_Debug*) {
  if (host_of(lua).stopped()) {
    luaL_error(lua, "The script stopped.");
  }
}

/// Put a value on the stack of Lua.
void push(lua_State* lua, const ScriptValue& value) {
  if (const auto* logical = std::get_if<bool>(&value)) {
    lua_pushboolean(lua, *logical);
  } else if (const auto* whole = std::get_if<int>(&value)) {
    lua_pushinteger(lua, *whole);
  } else if (const auto* real = std::get_if<double>(&value)) {
    lua_pushnumber(lua, *real);
  } else if (const auto* text = std::get_if<std::string>(&value)) {
    lua_pushlstring(lua, text->data(), text->size());
  } else if (const auto* object = std::get_if<ObjectPointer>(&value); object != nullptr && *object) {
    new (lua_newuserdatauv(lua, sizeof(ObjectPointer), 0)) ObjectPointer(*object);
    luaL_setmetatable(lua, kObjectType);
  } else {
    lua_pushnil(lua);
  }
}

/// Return a value from the stack of Lua.
ScriptValue value_at(lua_State* lua, int index) {
  switch (lua_type(lua, index)) {
    case LUA_TBOOLEAN: return lua_toboolean(lua, index) != 0;
    case LUA_TNUMBER: {
      const lua_Number number = lua_tonumber(lua, index);
      const bool fits = lua_isinteger(lua, index) && number >= -2147483648.0 && number <= 2147483647.0;
      return fits ? ScriptValue(static_cast<int>(number)) : ScriptValue(static_cast<double>(number));
    }
    case LUA_TSTRING: {
      std::size_t size = 0;
      const char* text = lua_tolstring(lua, index, &size);
      return std::string(text, size);
    }
    case LUA_TUSERDATA:
      if (void* object = luaL_testudata(lua, index, kObjectType)) {
        return *static_cast<ObjectPointer*>(object);
      }
      return {};
    default: return {};
  }
}

/// Use a member of an object.
/// @param first    The place of the first argument on the stack.
/// @param assigns  True to change a property.
/// @return The number of results: the value, then the arguments that the
///         member changed.
int use_member(lua_State* lua, ScriptObject& object, const ScriptMember& member, int first, bool assigns = false) {
  ScriptCall call;
  call.assigns = assigns;
  for (int i = first; i <= lua_gettop(lua); ++i) {
    call.arguments.push_back(value_at(lua, i));
  }
  const ScriptResult result = member.use(object, call);
  if (!result.error.empty()) {
    return luaL_error(lua, "%s", result.error.c_str());
  }
  push(lua, result.value);
  for (const std::size_t output : call.outputs) {
    push(lua, call.arguments[output]);
  }
  return 1 + static_cast<int>(call.outputs.size());
}

/// Call a method. The values of the function are the object and the number of
/// the member.
int call_method(lua_State* lua) {
  const ObjectPointer object = *static_cast<ObjectPointer*>(lua_touserdata(lua, lua_upvalueindex(1)));
  const auto index = static_cast<std::size_t>(lua_tointeger(lua, lua_upvalueindex(2)));
  // With a colon, the object is also the first argument.
  const auto* first = static_cast<ObjectPointer*>(luaL_testudata(lua, 1, kObjectType));
  return use_member(lua, *object, object->members()[index], first != nullptr && *first == object ? 2 : 1);
}

/// Return a property, or a function for a method.
/// @param object  The place of the object on the stack.
/// @param name    The name of the member.
/// @return The number of results. 0 if there is no such member.
int read_member(lua_State* lua, int object, const char* name) {
  const ObjectPointer item = *static_cast<ObjectPointer*>(lua_touserdata(lua, object));
  const auto index = item->find(name);
  if (!index) {
    return 0;
  }
  if (const ScriptMember& member = item->members()[*index]; member.is_property) {
    return use_member(lua, *item, member, lua_gettop(lua) + 1);
  }
  lua_pushvalue(lua, object);
  lua_pushinteger(lua, static_cast<lua_Integer>(*index));
  lua_pushcclosure(lua, call_method, 2);
  return 1;
}

int object_index(lua_State* lua) {
  const char* name = luaL_checkstring(lua, 2);
  const int count = read_member(lua, 1, name);
  return count != 0 ? count : luaL_error(lua, "There is no member with the name %s.", name);
}
/// Change a property. The values on the stack are the object, the name and
/// the new value.
int object_set(lua_State* lua) {
  const char* name = luaL_checkstring(lua, 2);
  const ObjectPointer object = *static_cast<ObjectPointer*>(lua_touserdata(lua, 1));
  const auto index = object->find(name);
  if (!index || !object->members()[*index].is_writable) {
    return luaL_error(lua, "A script cannot change %s.", name);
  }
  return use_member(lua, *object, object->members()[*index], 3, true);
}
/// Return an element of a list: a call of the object is a call of its member
/// Item.
int object_call(lua_State* lua) {
  const ObjectPointer object = *static_cast<ObjectPointer*>(lua_touserdata(lua, 1));
  const auto index = object->find("Item");
  return index ? use_member(lua, *object, object->members()[*index], 2) : luaL_error(lua, "This object is not a list.");
}
int object_delete(lua_State* lua) {
  static_cast<ObjectPointer*>(lua_touserdata(lua, 1))->~ObjectPointer();
  return 0;
}

/// Find a name that is not a variable of the script in the global object.
int global_index(lua_State* lua) {
  return lua_type(lua, 2) == LUA_TSTRING ? read_member(lua, lua_upvalueindex(1), lua_tostring(lua, 2)) : 0;
}

/// Show a message. VBScript has a function with the same name.
int message_box(lua_State* lua) {
  host_of(lua).own_session()->show_message(luaL_tolstring(lua, 1, nullptr));
  return 0;
}
/// Ask the user for a text. The result is nil if the user does not answer.
int input_box(lua_State* lua) {
  const auto text = host_of(lua).own_session()->ask(luaL_checkstring(lua, 1), lua_toboolean(lua, 2) != 0);
  push(lua, text ? ScriptValue(*text) : ScriptValue());
  return 1;
}

/// Make an object from the name of its class.
int create_object(lua_State* lua) {
  const char* name = luaL_checkstring(lua, 1);
  ObjectPointer object = make_script_object(host_of(lua), name);
  if (!object) {
    return luaL_error(lua, "There is no class with the name %s.", name);
  }
  push(lua, std::move(object));
  return 1;
}

/// Prepare the libraries and the objects, then run the script. The two values
/// on the stack are the script and the global object.
int run_protected(lua_State* lua) {
  const Script& script = *static_cast<const Script*>(lua_touserdata(lua, 1));
  const auto& globals = *static_cast<const ObjectPointer*>(lua_touserdata(lua, 2));
  constexpr luaL_Reg kLibraries[] = {
      {LUA_GNAME, luaopen_base},      {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
      {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}, {LUA_COLIBNAME, luaopen_coroutine},
  };
  for (const luaL_Reg& library : kLibraries) {
    luaL_requiref(lua, library.name, library.func, 1);
    lua_pop(lua, 1);
  }
  // These functions read files, and compiled code that Lua does not examine.
  for (const char* name : {"dofile", "loadfile", "load"}) {
    lua_pushnil(lua);
    lua_setglobal(lua, name);
  }
  lua_register(lua, "MsgBox", message_box);
  lua_register(lua, "InputBox", input_box);
  lua_register(lua, "print", message_box);
  lua_register(lua, "CreateObject", create_object);

  constexpr luaL_Reg kObject[] = {
      {"__index", object_index}, {"__newindex", object_set}, {"__call", object_call}, {"__gc", object_delete}, {nullptr, nullptr}};
  luaL_newmetatable(lua, kObjectType);
  luaL_setfuncs(lua, kObject, 0);
  lua_pushboolean(lua, 0);
  lua_setfield(lua, -2, "__metatable");

  lua_pushglobaltable(lua);
  lua_newtable(lua);
  push(lua, globals);
  lua_pushcclosure(lua, global_index, 1);
  lua_setfield(lua, -2, "__index");
  lua_setmetatable(lua, -2);

  // The empty lines give the line numbers of the file.
  const std::string source = std::string(static_cast<std::size_t>(script.first_line - 1), '\n') + script.source;
  if (luaL_loadbufferx(lua, source.data(), source.size(), "=Line", "t") != LUA_OK) {
    return lua_error(lua);
  }
  lua_call(lua, 0, 0);
  return 0;
}

}  // namespace

std::string run_lua(const Script& script, ScriptHost& host) {
  const std::unique_ptr<lua_State, decltype(&lua_close)> lua(luaL_newstate(), lua_close);
  if (!lua) {
    return "There is not enough memory for the script.";
  }
  *static_cast<ScriptHost**>(lua_getextraspace(lua.get())) = &host;
  constexpr int kSteps = 10'000;
  lua_sethook(lua.get(), check_stop, LUA_MASKCOUNT, kSteps);
  ObjectPointer globals = make_script_globals(host);
  lua_pushcfunction(lua.get(), run_protected);
  lua_pushlightuserdata(lua.get(), const_cast<Script*>(&script));
  lua_pushlightuserdata(lua.get(), &globals);
  if (lua_pcall(lua.get(), 2, 0, 0) == LUA_OK) {
    return {};
  }
  if (host.stopped()) {
    return "The script stopped.";
  }
  const char* text = lua_tostring(lua.get(), -1);
  return text != nullptr ? text : "The script stopped with an error.";
}

}  // namespace openpcomm
