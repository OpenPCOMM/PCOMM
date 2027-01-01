// SPDX-License-Identifier: AGPL-3.0-only
// Connects the script objects to COM. Windows calls a script language an
// active script engine.
#include "active_script.h"

#ifdef _WIN32

#include <activscp.h>
#include <atlcomcli.h>
#include <oleauto.h>

#include <atomic>
#include <mutex>
#include <utility>

#include "text.h"

namespace openpcomm {

namespace {

/// The name of the object with the global names of a script.
constexpr const wchar_t* kGlobals = L"OpenPCOMM";

/// Counts the references to a COM object and finds its interfaces.
/// @tparam Interfaces  The interfaces of the object.
template <typename... Interfaces>
class ComObject : public Interfaces... {
 public:
  virtual ~ComObject() = default;
  STDMETHODIMP_(ULONG) AddRef() override { return ++references_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG left = --references_;
    if (left == 0) {
      delete this;
    }
    return left;
  }
  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    *out = nullptr;
    const auto look = [&]<typename Interface>(Interface* self) {
      if (*out == nullptr && (id == __uuidof(Interface) || id == IID_IUnknown)) {
        *out = self;
      }
    };
    (look(static_cast<Interfaces*>(this)), ...);
    if (*out == nullptr) {
      return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
  }

 private:
  std::atomic<ULONG> references_ = 1;
};

/// Return a text for COM. The caller deletes it.
BSTR to_bstr(std::string_view text) {
  const std::wstring wide = to_wide(text);
  return SysAllocStringLen(wide.data(), static_cast<UINT>(wide.size()));
}
/// Return the text of a COM text, which can be nullptr.
std::string from_bstr(BSTR text) {
  return text == nullptr ? std::string() : to_utf8({text, SysStringLen(text)});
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
    case VT_NULL:
    case VT_DISPATCH:
    case VT_UNKNOWN: break;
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

/// An object of a script as a COM object.
class Dispatch final : public ComObject<IDispatch> {
 public:
  explicit Dispatch(std::shared_ptr<ScriptObject> object) : object_(std::move(object)) {}

  STDMETHODIMP GetTypeInfoCount(UINT* count) override {
    *count = 0;
    return S_OK;
  }
  STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }

  /// Find the number of a member from its name.
  STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR* names, UINT count, LCID, DISPID* ids) override {
    for (UINT i = 0; i < count; ++i) {
      ids[i] = DISPID_UNKNOWN;
    }
    const auto index = count == 0 ? std::nullopt : object_->find(to_utf8(names[0]));
    if (!index || count > 1) {
      return DISP_E_UNKNOWNNAME;
    }
    ids[0] = static_cast<DISPID>(*index) + 1;
    return S_OK;
  }

  /// Use a member.
  STDMETHODIMP Invoke(DISPID id, REFIID, LCID, WORD flags, DISPPARAMS* parameters, VARIANT* result, EXCEPINFO* error,
                      UINT*) override;

 private:
  std::shared_ptr<ScriptObject> object_;
};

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
    out.pdispVal = new Dispatch(*object);
  }
}

STDMETHODIMP Dispatch::Invoke(DISPID id, REFIID, LCID, WORD flags, DISPPARAMS* parameters, VARIANT* result,
                              EXCEPINFO* error, UINT*) {
  const auto members = object_->members();
  if (id < 1 || static_cast<std::size_t>(id) > members.size() || (flags & (DISPATCH_METHOD | DISPATCH_PROPERTYGET)) == 0) {
    return DISP_E_MEMBERNOTFOUND;
  }
  // COM has the last argument first.
  ScriptCall call;
  const UINT count = parameters->cArgs;
  for (UINT i = 0; i < count; ++i) {
    call.arguments.push_back(from_variant(parameters->rgvarg[count - 1 - i]));
  }
  const ScriptResult value = members[static_cast<std::size_t>(id) - 1].use(*object_, call);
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
    if (output < count) {
      if (VARIANT& argument = parameters->rgvarg[count - 1 - output]; argument.vt == (VT_VARIANT | VT_BYREF)) {
        VariantClear(argument.pvarVal);
        to_variant(call.arguments[output], *argument.pvarVal);
      }
    }
  }
  if (result != nullptr) {
    VariantInit(result);
    to_variant(value.value, *result);
  }
  return S_OK;
}

/// Gives the objects to a script language and learns about its errors.
class Site final : public ComObject<IActiveScriptSite, IActiveScriptSiteWindow> {
 public:
  /// @param window  The owner of the message boxes.
  /// @param host    The program.
  Site(HWND window, ScriptHost& host) : window_(window), host_(host) {}

  /// Return the last error for the user, or an empty text.
  const std::string& error() const { return error_; }

  STDMETHODIMP GetLCID(LCID*) override { return E_NOTIMPL; }
  STDMETHODIMP GetItemInfo(LPCOLESTR, DWORD wanted, IUnknown** object, ITypeInfo** type) override {
    if ((wanted & SCRIPTINFO_ITYPEINFO) != 0 && type != nullptr) {
      *type = nullptr;
    }
    if ((wanted & SCRIPTINFO_IUNKNOWN) != 0) {
      *object = new Dispatch(make_script_globals(host_));
    }
    return S_OK;
  }
  STDMETHODIMP GetDocVersionString(BSTR*) override { return E_NOTIMPL; }
  STDMETHODIMP OnScriptTerminate(const VARIANT*, const EXCEPINFO*) override { return S_OK; }
  STDMETHODIMP OnStateChange(SCRIPTSTATE) override { return S_OK; }
  STDMETHODIMP OnEnterScript() override { return S_OK; }
  STDMETHODIMP OnLeaveScript() override { return S_OK; }

  /// Keep the text of an error.
  STDMETHODIMP OnScriptError(IActiveScriptError* error) override {
    EXCEPINFO info{};
    DWORD context = 0;
    ULONG line = 0;
    LONG column = 0;
    error->GetExceptionInfo(&info);
    if (info.pfnDeferredFillIn != nullptr) {
      info.pfnDeferredFillIn(&info);
    }
    error_ = from_bstr(info.bstrDescription);
    if (error_.empty()) {
      error_ = "The script has an error.";
    }
    if (SUCCEEDED(error->GetSourcePosition(&context, &line, &column))) {
      error_ = "Line " + std::to_string(line + 1) + ": " + error_;
    }
    SysFreeString(info.bstrSource);
    SysFreeString(info.bstrDescription);
    SysFreeString(info.bstrHelpFile);
    return S_OK;
  }

  STDMETHODIMP GetWindow(HWND* window) override {
    *window = window_;
    return S_OK;
  }
  STDMETHODIMP EnableModeless(BOOL) override { return S_OK; }

 private:
  HWND window_;
  ScriptHost& host_;
  std::string error_;
};

/// The 32-bit and the 64-bit interface have different names.
#ifdef _WIN64
using ActiveScriptParse = IActiveScriptParse64;
#else
using ActiveScriptParse = IActiveScriptParse32;
#endif

class ActiveScript final : public ScriptEngine {
 public:
  explicit ActiveScript(HWND window) : window_(window) {}

  std::string run(const Script& script, ScriptHost& host) override {
    if (FAILED(CoInitialize(nullptr))) {
      return "Windows cannot start the script language.";
    }
    const std::string error = run_engine(script, host);
    CoUninitialize();
    return error;
  }

  void interrupt() override {
    const std::lock_guard lock(mutex_);
    if (running_ != nullptr) {
      // Other threads can call this function.
      running_->InterruptScriptThread(SCRIPTTHREADID_ALL, nullptr, SCRIPTINTERRUPT_RAISEEXCEPTION);
    }
  }

 private:
  /// Set the language that interrupt() stops.
  void set_running(IActiveScript* engine) {
    const std::lock_guard lock(mutex_);
    running_ = engine;
  }

  /// Start the script language and run the script.
  std::string run_engine(const Script& script, ScriptHost& host) {
    CLSID language;
    CComPtr<IActiveScript> engine;
    CComPtr<ActiveScriptParse> parser;
    if (FAILED(CLSIDFromProgID(to_wide(script.language).c_str(), &language)) ||
        FAILED(CoCreateInstance(language, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IActiveScript),
                                reinterpret_cast<void**>(&engine))) ||
        FAILED(engine->QueryInterface(__uuidof(ActiveScriptParse), reinterpret_cast<void**>(&parser)))) {
      return "This computer does not have the script language " + script.language +
             ". New versions of Windows have VBScript only as an optional feature. You can also write the script in Lua.";
    }
    // The engine also holds a reference.
    Site* const site = new Site(window_, host);
    EXCEPINFO info{};
    HRESULT result = engine->SetScriptSite(site);
    if (SUCCEEDED(result)) {
      result = parser->InitNew();
    }
    if (SUCCEEDED(result)) {
      result = engine->AddNamedItem(kGlobals, SCRIPTITEM_ISVISIBLE | SCRIPTITEM_GLOBALMEMBERS);
    }
    if (SUCCEEDED(result)) {
      // The language starts to count with 0.
      result = parser->ParseScriptText(to_wide(script.source).c_str(), nullptr, nullptr, nullptr, 0,
                                       static_cast<ULONG>(script.first_line - 1), 0, nullptr, &info);
    }
    if (SUCCEEDED(result)) {
      set_running(engine);
      result = engine->SetScriptState(SCRIPTSTATE_CONNECTED);
    }
    set_running(nullptr);
    std::string error = site->error();
    if (error.empty() && FAILED(result)) {
      error = "The script language stopped with an error.";
    }
    engine->Close();
    site->Release();
    return error;
  }

  HWND window_;
  std::mutex mutex_;
  IActiveScript* running_ = nullptr;
};

}  // namespace

std::unique_ptr<ScriptEngine> make_active_script(CWnd& window) { return std::make_unique<ActiveScript>(window.m_hWnd); }

}  // namespace openpcomm

#else

namespace openpcomm {

namespace {

/// Tells the user that the script languages of Windows are not available.
class NoActiveScript final : public ScriptEngine {
 public:
  std::string run(const Script& script, ScriptHost&) override {
    return "The script language " + script.language + " operates only on Windows. Write the script in Lua.";
  }
  void interrupt() override {}
};

}  // namespace

std::unique_ptr<ScriptEngine> make_active_script(CWnd&) { return std::make_unique<NoActiveScript>(); }

}  // namespace openpcomm

#endif
