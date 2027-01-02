// SPDX-License-Identifier: AGPL-3.0-only
#include "accessibility.h"

#include <utility>

#ifdef _WIN32
#include <oleacc.h>
#include <winuser.h>

#include "com_object.h"
#include "language.h"
#include "script_dispatch.h"
#include "text.h"
#endif

namespace openpcomm {

AccessibleContent::AccessibleContent() : self_(std::make_shared<AccessibleContent*>(this)) {}
AccessibleContent::~AccessibleContent() { *self_ = nullptr; }

#ifdef _WIN32

namespace {

/// Return a function of a library that some versions of Windows do not have.
/// @tparam Function  The type of the function.
template <typename Function>
Function* function_of(HMODULE library, const char* name) {
  return library == nullptr ? nullptr
                            : reinterpret_cast<Function*>(reinterpret_cast<void*>(GetProcAddress(library, name)));
}

/// Return the library of Windows for screen readers, or a null pointer.
HMODULE oleacc() {
  static const HMODULE library = ::LoadLibrary(_T("oleacc.dll"));
  return library;
}

/// Tell all programs that look at the windows about an event.
void tell(DWORD event, HWND window, LONG child) {
  // Windows 95 does not have this function.
  static auto* const notify =
      function_of<void WINAPI(DWORD, HWND, LONG, LONG)>(::GetModuleHandle(_T("user32.dll")), "NotifyWinEvent");
  if (notify != nullptr && window != nullptr) {
    notify(event, window, OBJID_CLIENT, child);
  }
}

/// Return a text as a result of a COM function.
HRESULT give(const std::string& text, BSTR* out) {
  *out = text.empty() ? nullptr : to_bstr(text);
  return text.empty() ? S_FALSE : S_OK;
}

/// Return a number as a result of a COM function.
HRESULT give(LONG number, VARIANT* out) {
  out->vt = VT_I4;
  out->lVal = number;
  return S_OK;
}

/// The object that a screen reader gets for a window. The child 0 is the
/// window, and the parts have the numbers from 1.
class AccessibleWindow : public ComObject<IAccessible> {
 public:
  /// @param window   The window.
  /// @param content  Points to the content, or to a null pointer after the
  ///                 content goes away.
  AccessibleWindow(HWND window, std::shared_ptr<AccessibleContent*> content)
      : window_(window), content_(std::move(content)) {}

  STDMETHODIMP QueryInterface(REFIID id, void** out) override {
    return ComObject::QueryInterface(id == IID_IDispatch ? IID_IAccessible : id, out);
  }

  // All programs use the interface itself, thus the functions of IDispatch
  // have no content.
  STDMETHODIMP GetTypeInfoCount(UINT* count) override {
    *count = 0;
    return S_OK;
  }
  STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
  STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
  STDMETHODIMP Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override {
    return E_NOTIMPL;
  }

  STDMETHODIMP get_accParent(IDispatch** out) override {
    *out = nullptr;
    auto* const find =
        function_of<HRESULT WINAPI(HWND, DWORD, REFIID, void**)>(oleacc(), "AccessibleObjectFromWindow");
    return find == nullptr ? S_FALSE
                           : find(window_, static_cast<DWORD>(OBJID_WINDOW), IID_IDispatch, reinterpret_cast<void**>(out));
  }
  STDMETHODIMP get_accChildCount(LONG* out) override {
    *out = content() == nullptr ? 0 : content()->accessible_count();
    return content() == nullptr ? E_FAIL : S_OK;
  }
  STDMETHODIMP get_accChild(VARIANT child, IDispatch** out) override {
    *out = nullptr;
    return is_known(child) ? S_FALSE : E_INVALIDARG;  // The parts are not objects.
  }
  STDMETHODIMP get_accName(VARIANT child, BSTR* out) override {
    return with(child, out, [&] { return give(content()->accessible_name(), out); },
                [&](const AccessibleItem& item) { return give(item.name, out); });
  }
  STDMETHODIMP get_accValue(VARIANT child, BSTR* out) override {
    return with(child, out, [&] { return give(content()->accessible_value(), out); },
                [&](const AccessibleItem&) { return give(std::string(), out); });
  }
  STDMETHODIMP get_accDescription(VARIANT child, BSTR* out) override {
    return with(child, out, [&] { return give(std::string(), out); },
                [&](const AccessibleItem& item) { return give(item.description, out); });
  }
  STDMETHODIMP get_accRole(VARIANT child, VARIANT* out) override {
    return with(child, out, [&] { return give(ROLE_SYSTEM_CLIENT, out); }, [&](const AccessibleItem& item) {
      return give(item.role == AccessibleItem::Role::Button ? ROLE_SYSTEM_PUSHBUTTON : ROLE_SYSTEM_STATICTEXT, out);
    });
  }
  STDMETHODIMP get_accState(VARIANT child, VARIANT* out) override {
    const LONG focused = ::GetFocus() == window_ ? STATE_SYSTEM_FOCUSED : 0;
    return with(child, out, [&] { return give(STATE_SYSTEM_FOCUSABLE | focused, out); }, [&](const AccessibleItem& item) {
      LONG state = STATE_SYSTEM_FOCUSABLE;
      if (child.lVal - 1 == content()->accessible_focus()) {
        state |= focused;
      }
      if (item.role == AccessibleItem::Role::Text) {
        state |= STATE_SYSTEM_READONLY;
      }
      if (item.selected) {
        state |= STATE_SYSTEM_SELECTED | STATE_SYSTEM_PRESSED;
      }
      return give(item.enabled ? state : STATE_SYSTEM_UNAVAILABLE, out);
    });
  }
  STDMETHODIMP get_accHelp(VARIANT, BSTR* out) override { return give(std::string(), out); }
  STDMETHODIMP get_accHelpTopic(BSTR* file, VARIANT, LONG*) override { return give(std::string(), file); }
  STDMETHODIMP get_accKeyboardShortcut(VARIANT, BSTR* out) override { return give(std::string(), out); }
  STDMETHODIMP get_accFocus(VARIANT* out) override {
    const int part = content() == nullptr || ::GetFocus() != window_ ? -1 : content()->accessible_focus();
    return part < 0 ? give_nothing(out) : give(part + 1, out);
  }
  STDMETHODIMP get_accSelection(VARIANT* out) override {
    for (int i = 0; content() != nullptr && i < content()->accessible_count(); ++i) {
      if (content()->accessible_item(i).selected) {
        return give(i + 1, out);
      }
    }
    return give_nothing(out);
  }
  STDMETHODIMP get_accDefaultAction(VARIANT child, BSTR* out) override {
    return with(child, out, [&] { return give(std::string(), out); }, [&](const AccessibleItem& item) {
      const bool button = item.role == AccessibleItem::Role::Button;
      return give(button ? window_to_utf8(tr("Press")) : std::string(), out);
    });
  }
  STDMETHODIMP accSelect(LONG flags, VARIANT child) override {
    if (!is_known(child)) {
      return E_INVALIDARG;
    }
    if ((flags & SELFLAG_TAKEFOCUS) != 0) {
      ::SetFocus(window_);
    }
    return S_OK;
  }
  STDMETHODIMP accLocation(LONG* left, LONG* top, LONG* width, LONG* height, VARIANT child) override {
    if (!is_known(child)) {
      return E_INVALIDARG;
    }
    CRect place;
    ::GetClientRect(window_, &place);
    if (child.lVal > 0) {
      place = content()->accessible_item(child.lVal - 1).place;
    }
    ::MapWindowPoints(window_, nullptr, reinterpret_cast<POINT*>(&place), 2);
    *left = place.left;
    *top = place.top;
    *width = place.Width();
    *height = place.Height();
    return S_OK;
  }
  STDMETHODIMP accNavigate(LONG direction, VARIANT start, VARIANT* out) override {
    if (!is_known(start)) {
      return E_INVALIDARG;
    }
    const int count = content()->accessible_count();
    const LONG now = start.lVal;
    LONG next = 0;
    switch (direction) {
      case NAVDIR_FIRSTCHILD: next = now == 0 && count > 0 ? 1 : 0; break;
      case NAVDIR_LASTCHILD: next = now == 0 ? count : 0; break;
      case NAVDIR_NEXT:
      case NAVDIR_DOWN: next = now > 0 && now < count ? now + 1 : 0; break;
      case NAVDIR_PREVIOUS:
      case NAVDIR_UP: next = now > 1 ? now - 1 : 0; break;
      default: break;
    }
    return next == 0 ? give_nothing(out) : give(next, out);
  }
  STDMETHODIMP accHitTest(LONG x, LONG y, VARIANT* out) override {
    CPoint point(x, y);
    ::ScreenToClient(window_, &point);
    CRect all;
    ::GetClientRect(window_, &all);
    if (content() == nullptr || !all.PtInRect(point)) {
      return give_nothing(out);
    }
    for (int i = 0; i < content()->accessible_count(); ++i) {
      if (content()->accessible_item(i).place.PtInRect(point)) {
        return give(i + 1, out);
      }
    }
    return give(CHILDID_SELF, out);
  }
  STDMETHODIMP accDoDefaultAction(VARIANT child) override {
    if (!is_known(child) || child.lVal == 0) {
      return E_INVALIDARG;
    }
    content()->press_accessible(child.lVal - 1);
    return S_OK;
  }
  STDMETHODIMP put_accName(VARIANT, BSTR) override { return E_NOTIMPL; }
  STDMETHODIMP put_accValue(VARIANT, BSTR) override { return E_NOTIMPL; }

 private:
  /// Return the content, or a null pointer if the window does not exist.
  AccessibleContent* content() const { return ::IsWindow(window_) ? *content_ : nullptr; }
  /// Return true if a number is the window or one of its parts.
  bool is_known(const VARIANT& child) const {
    return content() != nullptr && child.vt == VT_I4 && child.lVal >= 0 && child.lVal <= content()->accessible_count();
  }
  static HRESULT give_nothing(VARIANT* out) {
    out->vt = VT_EMPTY;
    return S_FALSE;
  }
  /// Call one function for the window or a different one for a part.
  /// @param out  Gets an empty value if the number is not known.
  template <typename Out, typename ForWindow, typename ForItem>
  HRESULT with(const VARIANT& child, Out* out, const ForWindow& for_window, const ForItem& for_item) const {
    *out = Out{};
    if (!is_known(child)) {
      return E_INVALIDARG;
    }
    return child.lVal == 0 ? for_window() : for_item(content()->accessible_item(child.lVal - 1));
  }

  HWND window_;
  std::shared_ptr<AccessibleContent*> content_;
};

}  // namespace

bool AccessibleContent::answer_get_object(CWnd& window, WPARAM wparam, LPARAM lparam, LRESULT& out) {
  // A 64-bit program can send the number with zeros in the high half.
  if (static_cast<LONG>(lparam) != OBJID_CLIENT) {
    return false;
  }
  auto* const give_object = function_of<LRESULT WINAPI(REFIID, WPARAM, LPUNKNOWN)>(oleacc(), "LresultFromObject");
  if (give_object == nullptr) {
    return false;
  }
  // The thread of the windows needs COM only if there is a screen reader.
  static const HRESULT started = ::CoInitialize(nullptr);
  static_cast<void>(started);
  auto* const object = new AccessibleWindow(window.m_hWnd, self_);
  out = give_object(IID_IAccessible, wparam, static_cast<IAccessible*>(object));
  object->Release();
  return true;
}

void AccessibleContent::tell_changed(const CWnd& window, int index) {
  tell(EVENT_OBJECT_NAMECHANGE, window.GetSafeHwnd(), index + 1);
}

void AccessibleContent::tell_focus(const CWnd& window, int index) {
  tell(EVENT_OBJECT_FOCUS, window.GetSafeHwnd(), index + 1);
}

#else

// The MFC of Linux and the Mac has no function for screen readers.
bool AccessibleContent::answer_get_object(CWnd&, WPARAM, LPARAM, LRESULT&) { return false; }
void AccessibleContent::tell_changed(const CWnd&, int) {}
void AccessibleContent::tell_focus(const CWnd&, int) {}

#endif

}  // namespace openpcomm
