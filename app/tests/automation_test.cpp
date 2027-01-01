// SPDX-License-Identifier: AGPL-3.0-only
// Tests the automation objects from a different process, as Office uses them.
//
//   automation_test PROFILE
//
// Use tools/interface-smoke.sh to start it. The program registers its classes
// when it starts, thus it must start one time before this test.
#include <windows.h>

#include <ocidl.h>
#include <oleauto.h>

#include <cstdio>
#include <initializer_list>
#include <string>

namespace {

int failures = 0;

/// Show an error if a condition is not true.
#define CHECK(condition) check(__LINE__, #condition, condition)
void check(int line, const char* text, bool good) {
  if (!good) {
    std::printf("line %d: %s is not true\n", line, text);
    ++failures;
  }
}

/// A value of COM that deletes its data.
class Value {
 public:
  Value() { VariantInit(&data); }
  Value(const wchar_t* text) : Value() { data.vt = VT_BSTR, data.bstrVal = SysAllocString(text); }
  Value(const std::wstring& text) : Value(text.c_str()) {}
  Value(int number) : Value() { data.vt = VT_I4, data.lVal = number; }
  Value(bool flag) : Value() { data.vt = VT_BOOL, data.boolVal = flag ? VARIANT_TRUE : VARIANT_FALSE; }
  /// Point to a variable.
  Value(long* number) : Value() { data.vt = VT_I4 | VT_BYREF, data.plVal = number; }
  Value(IDispatch* object) : Value() { data.vt = VT_DISPATCH, data.pdispVal = object, object->AddRef(); }
  Value(const Value& other) : Value() { copy(other); }
  Value& operator=(const Value& other) { return copy(other), *this; }
  void copy(const Value& other) { VariantCopy(&data, const_cast<VARIANT*>(&other.data)); }
  ~Value() { VariantClear(&data); }

  bool operator==(const wchar_t* text) const { return data.vt == VT_BSTR && std::wstring(data.bstrVal) == text; }
  bool operator==(int number) const { return data.vt == VT_I4 && data.lVal == number; }
  bool operator==(bool flag) const { return data.vt == VT_BOOL && (data.boolVal != VARIANT_FALSE) == flag; }

  /// Use a member with late binding.
  /// @param flags      DISPATCH_METHOD, or how to use a property.
  /// @param arguments  The arguments in the order of the source.
  Value use(const wchar_t* name, WORD flags, std::initializer_list<Value> arguments) const {
    Value out;
    DISPID id = DISPID_VALUE;
    auto* text = const_cast<wchar_t*>(name);
    last_result = data.vt != VT_DISPATCH || data.pdispVal == nullptr ? E_POINTER
                  : *name == 0 ? S_OK : data.pdispVal->GetIDsOfNames(IID_NULL, &text, 1, LOCALE_USER_DEFAULT, &id);
    if (FAILED(last_result)) {
      return out;
    }
    VARIANT list[10];
    UINT count = static_cast<UINT>(arguments.size());
    for (const Value& argument : arguments) {
      list[--count] = argument.data;
    }
    DISPID put = DISPID_PROPERTYPUT;
    const bool assigns = flags == DISPATCH_PROPERTYPUT;
    DISPPARAMS parameters{list, assigns ? &put : nullptr, static_cast<UINT>(arguments.size()), assigns ? 1u : 0u};
    EXCEPINFO error{};
    last_result = data.pdispVal->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &parameters, &out.data, &error, nullptr);
    last_error = error.bstrDescription != nullptr ? error.bstrDescription : L"";
    SysFreeString(error.bstrSource);
    SysFreeString(error.bstrDescription);
    return out;
  }
  Value get(const wchar_t* name, std::initializer_list<Value> arguments = {}) const {
    return use(name, DISPATCH_METHOD | DISPATCH_PROPERTYGET, arguments);
  }
  void put(const wchar_t* name, const Value& value) const { use(name, DISPATCH_PROPERTYPUT, {value}); }

  VARIANT data;
  static HRESULT last_result;
  static std::wstring last_error;
};
HRESULT Value::last_result = S_OK;
std::wstring Value::last_error;

/// Make an object from its name.
Value create(const wchar_t* name) {
  CLSID id;
  IDispatch* object = nullptr;
  const HRESULT named = CLSIDFromProgID(name, &id);
  const HRESULT made = CoCreateInstance(id, nullptr, CLSCTX_LOCAL_SERVER, IID_IDispatch, reinterpret_cast<void**>(&object));
  if (FAILED(named) || FAILED(made)) {
    std::printf("%ls: %lx %lx\n", name, static_cast<unsigned long>(named), static_cast<unsigned long>(made));
    ++failures;
    return {};
  }
  Value out(object);
  object->Release();
  return out;
}

/// Do the messages of this thread. The events come with them.
void wait_events(DWORD time) {
  const DWORD start = GetTickCount();
  while (GetTickCount() - start < time) {
    MSG message;
    while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
      DispatchMessageA(&message);
    }
    Sleep(5);
  }
}

/// Gets the events of an object and writes their names and arguments.
class Sink : public IDispatch {
 public:
  explicit Sink(const Value& source) {
    IProvideClassInfo2* info = nullptr;
    IConnectionPointContainer* container = nullptr;
    CHECK(SUCCEEDED(source.data.pdispVal->QueryInterface(IID_IProvideClassInfo2, reinterpret_cast<void**>(&info))));
    CHECK(SUCCEEDED(source.data.pdispVal->QueryInterface(IID_IConnectionPointContainer, reinterpret_cast<void**>(&container))));
    if (info != nullptr && container != nullptr) {
      CHECK(SUCCEEDED(info->GetGUID(GUIDKIND_DEFAULT_SOURCE_DISP_IID, &id_)));
      CHECK(SUCCEEDED(container->FindConnectionPoint(id_, &point_)));
      ITypeInfo* type = nullptr;
      CHECK(SUCCEEDED(info->GetClassInfo(&type)));
      ITypeLib* library = nullptr;
      UINT index = 0;
      if (type != nullptr && SUCCEEDED(type->GetContainingTypeLib(&library, &index))) {
        CHECK(SUCCEEDED(library->GetTypeInfoOfGuid(id_, &events_)));
        library->Release();
        type->Release();
      }
    }
    if (point_ != nullptr) {
      CHECK(SUCCEEDED(point_->Advise(this, &number_)));
    }
    if (info != nullptr) {
      info->Release();
    }
    if (container != nullptr) {
      container->Release();
    }
  }
  virtual ~Sink() {
    if (point_ != nullptr) {
      CHECK(point_->Unadvise(number_) == S_OK);
      point_->Release();
    }
    if (events_ != nullptr) {
      events_->Release();
    }
  }

  std::wstring log;

  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    const bool good = id == IID_IUnknown || id == IID_IDispatch || id == id_;
    *out = good ? this : nullptr;
    return good ? S_OK : E_NOINTERFACE;
  }
  // The object lives longer than each use of it.
  STDMETHODIMP_(ULONG) AddRef() override { return 2; }
  STDMETHODIMP_(ULONG) Release() override { return 1; }
  STDMETHODIMP GetTypeInfoCount(UINT* count) override { return *count = 0, S_OK; }
  STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
  STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
  STDMETHODIMP Invoke(DISPID id, REFIID, LCID, WORD, DISPPARAMS* parameters, VARIANT*, EXCEPINFO*, UINT*) override {
    BSTR name = nullptr;
    if (events_ != nullptr) {
      events_->GetDocumentation(id, &name, nullptr, nullptr, nullptr);
    }
    log += name != nullptr ? name : L"?";
    SysFreeString(name);
    for (UINT i = parameters->cArgs; i-- > 0;) {
      VARIANT& argument = parameters->rgvarg[i];
      if (argument.vt == VT_BSTR) {
        log += std::wstring(L" ") + argument.bstrVal;
      } else if (argument.vt == VT_I4) {
        log += L" " + std::to_wstring(argument.lVal);
      } else if (argument.vt == (VT_BOOL | VT_BYREF)) {
        *argument.pboolVal = VARIANT_FALSE;  // Keep the key.
        log += L" flag";
      } else if (argument.vt == VT_DISPATCH) {
        log += L" object";
      }
    }
    log += L";";
    return S_OK;
  }

 private:
  IID id_{};
  IConnectionPoint* point_ = nullptr;
  ITypeInfo* events_ = nullptr;
  DWORD number_ = 0;
};

constexpr bool kYes = true;

/// Use all objects.
/// @param profile  The path of a session file.
void test(const std::wstring& profile) {
  const Value manager = create(L"PCOMM.autECLConnMgr"), list = create(L"PCOMM.autECLConnList");
  if (failures > 0) {
    return;
  }
  Sink starts(manager);
  manager.get(L"RegisterStartEvent");
  CHECK(list.get(L"Count") == 0);
  manager.get(L"StartConnection", {L"PROFILE='" + profile + L"' CONNNAME=C WINSTATE=MIN"});
  CHECK(SUCCEEDED(Value::last_result));
  list.get(L"Refresh");
  CHECK(list.get(L"Count") == 1);
  // The default member is Item.
  const Value first = list.get(L"", {1});
  CHECK(first.get(L"Name") == L"C");
  CHECK(first.get(L"Handle") == 'C');
  CHECK(list.get(L"FindConnectionByName", {L"X"}).data.pdispVal == nullptr);

  const Value space = create(L"PCOMM.autECLPS"), session = create(L"PCOMM.autECLSession");
  space.get(L"GetText");
  CHECK(Value::last_result == DISP_E_EXCEPTION && Value::last_error == L"Select a session first.");
  space.get(L"SetConnectionByHandle", {first.get(L"Handle")});
  session.get(L"SetConnectionByName", {L"C"});
  CHECK(session.get(L"autECLOIA").get(L"WaitForInputReady", {10000}) == kYes);
  CHECK(space.get(L"WaitForString", {L"READY", 0, 0, 10000, true, true}) == kYes);
  CHECK(space.get(L"NumRows") == 24);
  CHECK(session.get(L"ConnType") == L"DISP3270");
  long row = 1, column = 1;
  CHECK(space.get(L"SearchText", {L"READY", 1, &row, &column}) == kYes);
  CHECK(row == 3 && column == 2);

  {
    Sink screen(space);
    space.get(L"RegisterPSEvent");
    space.get(L"SendKeys", {L"[home]hello[enter]"});
    CHECK(space.get(L"WaitForString", {L"COMMAND HELLO", 0, 0, 10000, true}) == kYes);
    wait_events(300);
    CHECK(screen.log.find(L"NotifyPSEvent;") == 0);
    space.get(L"UnregisterPSEvent");
    screen.log.clear();
    wait_events(300);
    CHECK(screen.log == L"NotifyPSStop 0;");
  }

  // The list of the fields is a property with an argument.
  const Value fields = space.get(L"autECLFieldList");
  fields.get(L"Refresh");
  const int count = static_cast<int>(fields.get(L"Count").data.lVal);
  CHECK(count > 1);
  const Value field = fields.use(L"Item", DISPATCH_PROPERTYGET, {1});
  CHECK(field.get(L"StartRow").data.vt == VT_I4);
  CHECK(space.get(L"autECLFieldList", {1}).get(L"StartRow") == static_cast<int>(field.get(L"StartRow").data.lVal));
  Value elements;
  DISPPARAMS none{};
  CHECK(SUCCEEDED(fields.data.pdispVal->Invoke(DISPID_NEWENUM, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &none,
                                               &elements.data, nullptr, nullptr)));
  IEnumVARIANT* walk = nullptr;
  int seen = 0;
  if (elements.data.vt == VT_UNKNOWN &&
      SUCCEEDED(elements.data.punkVal->QueryInterface(IID_IEnumVARIANT, reinterpret_cast<void**>(&walk)))) {
    for (Value item; walk->Next(1, &item.data, nullptr) == S_OK; item = Value()) {
      ++seen;
    }
    walk->Release();
  }
  CHECK(seen == count);

  // An argument with a name.
  DISPID ids[2];
  wchar_t method[] = L"GetText", length[] = L"length";
  LPOLESTR names[] = {method, length};
  CHECK(SUCCEEDED(space.data.pdispVal->GetIDsOfNames(IID_NULL, names, 2, LOCALE_USER_DEFAULT, ids)));
  Value five(5), text;
  DISPPARAMS by_name{&five.data, &ids[1], 1, 1};
  CHECK(SUCCEEDED(space.data.pdispVal->Invoke(ids[0], IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &by_name, &text.data,
                                              nullptr, nullptr)));
  CHECK(text == L" OPEN");

  // The objects that get other objects.
  const Value recognition = create(L"PCOMM.autECLScreenReco"), screen = create(L"PCOMM.autECLScreenDesc");
  screen.get(L"AddString", {L"READY"});
  CHECK(recognition.get(L"IsMatch", {space, screen}) == kYes);
  {
    Sink found(recognition);
    recognition.get(L"AddPS", {space});
    recognition.get(L"RegisterScreen", {screen});
    wait_events(300);
    CHECK(found.log == L"NotifyRecoEvent object object;");
  }

  const Value window = session.get(L"autECLWinMetrics");
  CHECK(window.get(L"Minimized") == kYes);
  window.put(L"Minimized", false);
  CHECK(window.get(L"Minimized") == false);
  window.put(L"WindowTitle", L"Test title");
  CHECK(window.get(L"WindowTitle") == L"Test title");
  window.put(L"Name", L"D");
  CHECK(Value::last_result == DISP_E_MEMBERNOTFOUND);
  CHECK(session.get(L"autECLXfer").get(L"SendFile", {L"sent.txt", L"sent", L"ASCII CRLF"}).data.vt == VT_I4);

  starts.log.clear();
  manager.get(L"StopConnection", {L"C", L"SAVEPROFILE=NO"});
  CHECK(SUCCEEDED(Value::last_result));
  wait_events(300);
  CHECK(starts.log == L"NotifyStartEvent 67;");
  CHECK(first.get(L"Started") == false);
}

}  // namespace

int main(int count, char** arguments) {
  char path[MAX_PATH] = "";
  if (count != 2 || GetFullPathNameA(arguments[1], MAX_PATH, path, nullptr) == 0) {
    return 2;
  }
  CoInitialize(nullptr);
  test(std::wstring(path, path + lstrlenA(path)));
  CoUninitialize();
  std::printf("automation: %d errors\n", failures);
  return failures == 0 ? 0 : 1;
}
