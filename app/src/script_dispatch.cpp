// SPDX-License-Identifier: AGPL-3.0-only
#include "script_dispatch.h"

#ifdef _WIN32

#include <afxwin.h>
#include <atlcomcli.h>
#include <ocidl.h>
#include <olectl.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

#include "com_object.h"
#include "openpcomm/ascii.h"
#include "text.h"

namespace openpcomm {

/// Gives the script object of a COM object of this program.
struct ScriptPointer : IUnknown {
  virtual const std::shared_ptr<ScriptObject>& object() const = 0;
};

}  // namespace openpcomm

__CRT_UUID_DECL(openpcomm::ScriptPointer, 0xe36b1f00, 0xc2ac, 0x41e5, 0xac, 0x5d, 0x8d, 0x4d, 0x27, 0xb8, 0xbd, 0xff)

namespace openpcomm {

namespace {

std::atomic<int> object_count{0};

/// Return an ID of a class as a number.
/// @return False if the class is not in the type library.
bool id_of(const ScriptObject& object, ScriptId part, GUID& out) {
  const auto names = script_class_names();
  return std::ranges::find(names, object.name()) != names.end() &&
         SUCCEEDED(CLSIDFromString(to_wide(script_id(object.name(), part)).c_str(), &out));
}

// ---------------------------------------------------------------------------
// Values

/// Return the script object of a COM object, or a null pointer.
std::shared_ptr<ScriptObject> object_of(IUnknown* item) {
  CComPtr<ScriptPointer> pointer;
  return item != nullptr && SUCCEEDED(item->QueryInterface(__uuidof(ScriptPointer), reinterpret_cast<void**>(&pointer)))
             ? pointer->object()
             : nullptr;
}

/// Return the value of a variant. A variant can point to a different one.
ScriptValue from_variant(const VARIANT& value) {
  const VARIANT* item = &value;
  while (item->vt == (VT_VARIANT | VT_BYREF)) {
    item = item->pvarVal;
  }
  VARIANT plain;
  VariantInit(&plain);
  // This also follows a pointer to a simple value.
  if (item->vt == VT_ERROR || FAILED(VariantCopyInd(&plain, const_cast<VARIANT*>(item)))) {
    return {};
  }
  ScriptValue out;
  switch (plain.vt) {
    case VT_EMPTY:
    case VT_NULL: break;
    case VT_DISPATCH:
    case VT_UNKNOWN: out = object_of(plain.punkVal); break;
    case VT_BOOL: out = plain.boolVal != VARIANT_FALSE; break;
    case VT_BSTR: out = from_bstr(plain.bstrVal); break;
    case VT_UI1:
    case VT_I2:
    case VT_I4:
      if (SUCCEEDED(VariantChangeType(&plain, &plain, 0, VT_I4))) {
        out = static_cast<int>(plain.lVal);
      }
      break;
    default:
      if (SUCCEEDED(VariantChangeType(&plain, &plain, 0, VT_R8))) {
        out = plain.dblVal;
      }
      break;
  }
  VariantClear(&plain);
  return out;
}

/// Write a value to a variant.
/// @param out  An empty variant.
void to_variant(const ScriptValue& value, VARIANT& out) {
  if (const auto* logical = std::get_if<bool>(&value)) {
    out.vt = VT_BOOL;
    out.boolVal = *logical ? VARIANT_TRUE : VARIANT_FALSE;
  } else if (const auto* whole = std::get_if<int>(&value)) {
    out.vt = VT_I4;
    out.lVal = *whole;
  } else if (const auto* real = std::get_if<double>(&value)) {
    out.vt = VT_R8;
    out.dblVal = *real;
  } else if (const auto* text = std::get_if<std::string>(&value)) {
    out.vt = VT_BSTR;
    out.bstrVal = to_bstr(*text);
  } else if (const auto* object = std::get_if<std::shared_ptr<ScriptObject>>(&value)) {
    out.vt = VT_DISPATCH;
    out.pdispVal = *object ? make_dispatch(*object) : nullptr;
  }
}

/// Write a value to the variable that an argument points to. An argument
/// that is not a pointer does not change.
void write_back(const ScriptValue& value, VARIANT& argument) {
  if ((argument.vt & VT_BYREF) == 0) {
    return;
  }
  CComVariant out;
  to_variant(value, out);
  const auto type = static_cast<VARTYPE>(argument.vt & ~VT_BYREF);
  if (type == VT_VARIANT) {
    VariantCopy(argument.pvarVal, &out);
  } else if (SUCCEEDED(out.ChangeType(type))) {
    switch (type) {
      case VT_I2: *argument.piVal = out.iVal; break;
      case VT_I4: *argument.plVal = out.lVal; break;
      case VT_INT: *argument.pintVal = out.intVal; break;
      case VT_R4: *argument.pfltVal = out.fltVal; break;
      case VT_R8: *argument.pdblVal = out.dblVal; break;
      case VT_BOOL: *argument.pboolVal = out.boolVal; break;
      default: break;
    }
  }
}

// ---------------------------------------------------------------------------
// Events

/// Sends the events of an object to the programs that want them. It has a
/// thread while there is one such program.
class EventSource : public std::enable_shared_from_this<EventSource> {
 public:
  explicit EventSource(std::shared_ptr<ScriptObject> object) : object_(std::move(object)) {}

  /// Add a program.
  /// @param sink  Its object.
  /// @return The number of the program.
  DWORD add(IDispatch* sink) {
    const std::lock_guard lock(mutex_);
    sinks_[++last_] = sink;
    if (!running_) {
      running_ = true;
      auto* const self = new std::shared_ptr<EventSource>(shared_from_this());
      if (AfxBeginThread(run, self) == nullptr) {
        running_ = false;
        delete self;
      }
    }
    return last_;
  }
  /// Remove a program.
  /// @return False if there is no such program.
  bool remove(DWORD number) {
    const std::lock_guard lock(mutex_);
    return sinks_.erase(number) != 0;
  }
  /// Stop the thread. It can operate for a short time after this.
  void stop() {
    const std::lock_guard lock(mutex_);
    sinks_.clear();
  }

 private:
  /// The function of the thread.
  /// @param parameter  A pointer to the object. The function deletes it.
  static UINT run(void* parameter) {
    const std::unique_ptr<std::shared_ptr<EventSource>> self(static_cast<std::shared_ptr<EventSource>*>(parameter));
    start_free_threads();
    EventSource& source = **self;
    constexpr DWORD kPause = 50;
    while (source.is_needed()) {
      source.object_->poll([&source](ScriptEvent& event) { source.fire(event); });
      Sleep(kPause);
    }
    CoUninitialize();
    return 0;
  }
  bool is_needed() {
    const std::lock_guard lock(mutex_);
    running_ = !sinks_.empty();
    return running_;
  }

  /// Give an event to all programs.
  void fire(ScriptEvent& event) {
    const auto types = object_->events();
    const auto type = std::ranges::find(types, event.name, &ScriptEventType::name);
    const auto number = static_cast<DISPID>(type - types.begin()) + 1;
    // COM has the last argument first.
    std::vector<ScriptValue>& values = event.call.arguments;
    std::vector<CComVariant> arguments(values.size()), variables(values.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
      CComVariant& argument = arguments[values.size() - 1 - i];
      to_variant(values[i], type->changes(i) ? variables[i] : argument);
      if (type->changes(i)) {
        argument.vt = VT_BYREF | VT_BOOL;
        argument.pboolVal = &variables[i].boolVal;
      }
    }
    DISPPARAMS parameters{arguments.data(), nullptr, static_cast<UINT>(arguments.size()), 0};
    const std::map<DWORD, CComPtr<IDispatch>> sinks = [this] {
      const std::lock_guard lock(mutex_);
      return sinks_;
    }();
    for (const auto& [key, sink] : sinks) {
      const HRESULT result =
          sink->Invoke(number, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &parameters, nullptr, nullptr, nullptr);
      if (result == RPC_E_DISCONNECTED || result == CO_E_OBJNOTCONNECTED ||
          result == HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE)) {
        remove(key);  // The program ended.
      }
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
      if (type->changes(i)) {
        values[i] = variables[i].boolVal != VARIANT_FALSE;
      }
    }
  }

  std::shared_ptr<ScriptObject> object_;
  std::mutex mutex_;
  std::map<DWORD, CComPtr<IDispatch>> sinks_;
  DWORD last_ = 0;
  bool running_ = false;  ///< The thread operates.
};

/// The place where a program asks for the events of an object.
class ConnectionPoint final : public ComObject<IConnectionPoint> {
 public:
  ConnectionPoint(IConnectionPointContainer* owner, std::shared_ptr<EventSource> source, const GUID& id)
      : owner_(owner), source_(std::move(source)), id_(id) {}

  STDMETHODIMP GetConnectionInterface(IID* id) override { return *id = id_, S_OK; }
  STDMETHODIMP GetConnectionPointContainer(IConnectionPointContainer** out) override { return owner_.CopyTo(out); }
  STDMETHODIMP Advise(IUnknown* program, DWORD* number) override {
    CComPtr<IDispatch> sink;
    if (program == nullptr || (FAILED(program->QueryInterface(id_, reinterpret_cast<void**>(&sink))) &&
                               FAILED(program->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&sink))))) {
      return CONNECT_E_CANNOTCONNECT;
    }
    *number = source_->add(sink);
    return S_OK;
  }
  STDMETHODIMP Unadvise(DWORD number) override { return source_->remove(number) ? S_OK : CONNECT_E_NOCONNECTION; }
  STDMETHODIMP EnumConnections(IEnumConnections**) override { return E_NOTIMPL; }

 private:
  CComPtr<IConnectionPointContainer> owner_;
  std::shared_ptr<EventSource> source_;
  GUID id_;
};

// ---------------------------------------------------------------------------
// Lists

/// Gives the elements of a list one after the other.
/// @tparam Interface  The COM interface.
/// @tparam Item       The type of an element for COM.
/// @tparam Value      The type of an element in this program.
/// @tparam kCopy      Copies an element to COM.
template <typename Interface, typename Item, typename Value, void (*kCopy)(const Value&, Item&)>
class Enumerator final : public ComObject<Interface> {
 public:
  explicit Enumerator(std::vector<Value> items, std::size_t next = 0) : items_(std::move(items)), next_(next) {}

  STDMETHODIMP Next(ULONG count, Item* out, ULONG* given) override {
    ULONG done = 0;
    for (; done < count && next_ < items_.size(); ++done) {
      kCopy(items_[next_++], out[done]);
    }
    if (given != nullptr) {
      *given = done;
    }
    return done == count ? S_OK : S_FALSE;
  }
  STDMETHODIMP Skip(ULONG count) override {
    const bool good = count <= items_.size() - next_;
    next_ = good ? next_ + count : items_.size();
    return good ? S_OK : S_FALSE;
  }
  STDMETHODIMP Reset() override { return next_ = 0, S_OK; }
  STDMETHODIMP Clone(Interface** out) override { return *out = new Enumerator(items_, next_), S_OK; }

 private:
  std::vector<Value> items_;
  std::size_t next_;
};

void copy_value(const ScriptValue& value, VARIANT& out) {
  VariantInit(&out);
  to_variant(value, out);
}
void copy_point(const CComPtr<IConnectionPoint>& value, IConnectionPoint*& out) {
  out = value;
  out->AddRef();
}
using ValueEnumerator = Enumerator<IEnumVARIANT, VARIANT, ScriptValue, copy_value>;
using PointEnumerator = Enumerator<IEnumConnectionPoints, IConnectionPoint*, CComPtr<IConnectionPoint>, copy_point>;

// ---------------------------------------------------------------------------
// The object

/// Return the number of a parameter from its name.
std::optional<DISPID> parameter_number(const ScriptMember& member, std::string_view name) {
  const auto names = member.parameter_names();
  const auto found = std::ranges::find_if(names, [name](std::string_view item) { return ascii::same(item, name); });
  return found == names.end() ? std::nullopt : std::optional(static_cast<DISPID>(found - names.begin()));
}

/// A script object as a COM object. Each thread can use it.
class Dispatch final : public ComObject<IDispatch, IProvideClassInfo2, IConnectionPointContainer, ScriptPointer> {
 public:
  explicit Dispatch(std::shared_ptr<ScriptObject> object) : object_(std::move(object)) {
    ++object_count;
    in_library_ = id_of(*object_, ScriptId::Members, members_id_) && type_library() != nullptr;
    if (const auto make = com_function<HRESULT WINAPI(IUnknown*, IUnknown**)>("CoCreateFreeThreadedMarshaler")) {
      make(static_cast<IDispatch*>(this), &marshaler_);
    }
    if (in_library_ && !object_->events().empty()) {
      source_ = std::make_shared<EventSource>(object_);
    }
  }
  ~Dispatch() override {
    if (source_) {
      source_->stop();
    }
    --object_count;
  }

  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    if (id == IID_IMarshal && marshaler_) {
      return marshaler_->QueryInterface(id, out);
    }
    if (in_library_ && id == members_id_) {
      return ComObject::QueryInterface(IID_IDispatch, out);
    }
    if ((id == IID_IConnectionPointContainer && !source_) ||
        ((id == IID_IProvideClassInfo || id == IID_IProvideClassInfo2) && !in_library_)) {
      *out = nullptr;
      return E_NOINTERFACE;
    }
    if (id == IID_IProvideClassInfo) {
      return ComObject::QueryInterface(IID_IProvideClassInfo2, out);
    }
    return ComObject::QueryInterface(id, out);
  }

  const std::shared_ptr<ScriptObject>& object() const override { return object_; }

  // IDispatch.
  STDMETHODIMP GetTypeInfoCount(UINT* count) override { return *count = in_library_ ? 1 : 0, S_OK; }
  STDMETHODIMP GetTypeInfo(UINT index, LCID, ITypeInfo** out) override {
    *out = nullptr;
    return !in_library_ ? E_NOTIMPL : index != 0 ? DISP_E_BADINDEX : type_library()->GetTypeInfoOfGuid(members_id_, out);
  }
  STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR* names, UINT count, LCID, DISPID* ids) override;
  STDMETHODIMP Invoke(DISPID id, REFIID, LCID, WORD flags, DISPPARAMS* parameters, VARIANT* result, EXCEPINFO* error,
                      UINT*) override;

  // IProvideClassInfo2.
  STDMETHODIMP GetClassInfo(ITypeInfo** out) override {
    GUID id;
    *out = nullptr;
    return id_of(*object_, ScriptId::Class, id) ? type_library()->GetTypeInfoOfGuid(id, out) : E_FAIL;
  }
  STDMETHODIMP GetGUID(DWORD kind, GUID* out) override {
    return kind == GUIDKIND_DEFAULT_SOURCE_DISP_IID && source_ && id_of(*object_, ScriptId::Events, *out) ? S_OK : E_INVALIDARG;
  }

  // IConnectionPointContainer.
  STDMETHODIMP EnumConnectionPoints(IEnumConnectionPoints** out) override {
    std::vector<CComPtr<IConnectionPoint>> points(1);
    points[0].Attach(make_point());
    return *out = new PointEnumerator(std::move(points)), S_OK;
  }
  STDMETHODIMP FindConnectionPoint(REFIID id, IConnectionPoint** out) override {
    GUID events;
    const bool good = id_of(*object_, ScriptId::Events, events) && (id == events || id == IID_IDispatch);
    return *out = good ? make_point() : nullptr, good ? S_OK : CONNECT_E_NOCONNECTION;
  }

 private:
  /// The numbers that COM has for special members.
  static constexpr DISPID kItem = DISPID_VALUE, kList = DISPID_NEWENUM;

  IConnectionPoint* make_point() {
    GUID events;
    id_of(*object_, ScriptId::Events, events);
    return new ConnectionPoint(this, source_, events);
  }
  /// Return the member for a number of COM, or a null pointer.
  const ScriptMember* member_of(DISPID id) const {
    const auto members = object_->members();
    const auto index = id == kItem ? object_->find("Item") : std::optional(static_cast<std::size_t>(id) - 1);
    return index && *index < members.size() ? &members[*index] : nullptr;
  }
  /// Return all elements of a list.
  IUnknown* elements();

  std::shared_ptr<ScriptObject> object_;
  std::shared_ptr<EventSource> source_;  ///< A null pointer if the object has no events.
  CComPtr<IUnknown> marshaler_;          ///< Gives the object to each thread of this process.
  GUID members_id_{};
  bool in_library_ = false;
};

STDMETHODIMP Dispatch::GetIDsOfNames(REFIID, LPOLESTR* names, UINT count, LCID, DISPID* ids) {
  for (UINT i = 0; i < count; ++i) {
    ids[i] = DISPID_UNKNOWN;
  }
  const auto index = count == 0 ? std::nullopt : object_->find(to_utf8(names[0]));
  if (!index) {
    return DISP_E_UNKNOWNNAME;
  }
  const ScriptMember& member = object_->members()[*index];
  ids[0] = member.name == "Item" ? kItem : static_cast<DISPID>(*index) + 1;
  // The other names are the names of parameters.
  for (UINT i = 1; i < count; ++i) {
    const auto number = parameter_number(member, to_utf8(names[i]));
    if (!number) {
      return DISP_E_UNKNOWNNAME;
    }
    ids[i] = *number;
  }
  return S_OK;
}

IUnknown* Dispatch::elements() {
  const auto members = object_->members();
  ScriptCall call;
  const int count = std::get<int>(members[*object_->find("Count")].use(*object_, call).value);
  std::vector<ScriptValue> items;
  for (int i = 1; i <= count; ++i) {
    call.arguments = {i};
    items.push_back(members[*object_->find("Item")].use(*object_, call).value);
  }
  return new ValueEnumerator(std::move(items));
}

STDMETHODIMP Dispatch::Invoke(DISPID id, REFIID, LCID, WORD flags, DISPPARAMS* parameters, VARIANT* result,
                              EXCEPINFO* error, UINT*) {
  const bool assigns = (flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) != 0;
  if (id == kList && object_->find("Item")) {
    if (result != nullptr) {
      VariantInit(result);
      result->vt = VT_UNKNOWN;
      result->punkVal = elements();
    }
    return S_OK;
  }
  const ScriptMember* const member = member_of(id);
  if (member == nullptr || (assigns && !member->is_writable)) {
    return DISP_E_MEMBERNOTFOUND;
  }
  // COM has the last argument first, and the arguments with names before the
  // other ones.
  ScriptCall call;
  call.assigns = assigns;
  const UINT count = parameters->cArgs, named = assigns ? 0 : parameters->cNamedArgs;
  std::vector<VARIANT*> sources;
  for (UINT i = 0; i < count; ++i) {
    const std::size_t place = i < named ? static_cast<std::size_t>(parameters->rgdispidNamedArgs[i]) : count - 1 - i;
    constexpr std::size_t kMost = 32;
    if (place >= kMost) {
      return DISP_E_PARAMNOTFOUND;
    }
    if (place >= sources.size()) {
      sources.resize(place + 1);
      call.arguments.resize(place + 1);
    }
    sources[place] = &parameters->rgvarg[i];
    call.arguments[place] = from_variant(parameters->rgvarg[i]);
  }
  ScriptResult value = member->use(*object_, call);
  // An argument of a property without parameters selects an element of its
  // list.
  if (const auto* list = std::get_if<std::shared_ptr<ScriptObject>>(&value.value);
      member->is_property && !assigns && count > 0 && list != nullptr && *list) {
    const std::shared_ptr<ScriptObject> owner = *list;
    if (const auto item = owner->find("Item")) {
      value = owner->members()[*item].use(*owner, call);
    }
  }
  if (!value.error.empty()) {
    if (error != nullptr) {
      *error = {};
      error->wCode = 1001;
      error->bstrSource = to_bstr("OpenPCOMM");
      error->bstrDescription = to_bstr(value.error);
    }
    return DISP_E_EXCEPTION;
  }
  for (const std::size_t output : call.outputs) {
    if (output < sources.size() && sources[output] != nullptr) {
      write_back(call.arguments[output], *sources[output]);
    }
  }
  if (result != nullptr) {
    VariantInit(result);
    to_variant(value.value, *result);
  }
  return S_OK;
}

}  // namespace

// ---------------------------------------------------------------------------
// The public functions

BSTR to_bstr(std::string_view text) {
  const std::wstring wide = to_wide(text);
  return SysAllocStringLen(wide.data(), static_cast<UINT>(wide.size()));
}
std::string from_bstr(BSTR text) { return text == nullptr ? std::string() : to_utf8({text, SysStringLen(text)}); }

IDispatch* make_dispatch(std::shared_ptr<ScriptObject> object) { return new Dispatch(std::move(object)); }
int dispatch_count() { return object_count; }

ITypeLib* type_library() {
  static ITypeLib* const library = [] {
    TCHAR path[MAX_PATH] = _T("");
    GetModuleFileName(nullptr, path, MAX_PATH);
    ITypeLib* out = nullptr;
    LoadTypeLib(to_wide(window_to_utf8(path)).c_str(), &out);
    return out;
  }();
  return library;
}

}  // namespace openpcomm

#endif
