// SPDX-License-Identifier: AGPL-3.0-only
// Connects the script objects to COM. Windows calls a script language an
// active script engine.
#include "active_script.h"

#ifdef _WIN32

#include <activscp.h>
#include <atlcomcli.h>
#include <oleauto.h>

#include <mutex>

#include "com_object.h"
#include "script_dispatch.h"
#include "text.h"

namespace openpcomm {

namespace {

/// The name of the object with the global names of a script.
constexpr const wchar_t* kGlobals = L"OpenPCOMM";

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
      *object = make_dispatch(make_script_globals(host_));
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
