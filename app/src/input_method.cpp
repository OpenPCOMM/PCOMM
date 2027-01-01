// SPDX-License-Identifier: AGPL-3.0-only
#include "input_method.h"

#include <imm.h>

#include "text.h"

namespace openpcomm {

namespace {

/// The functions for input methods.
struct Functions {
  decltype(&::ImmGetContext) get_context = nullptr;
  decltype(&::ImmReleaseContext) release_context = nullptr;
  decltype(&::ImmSetCompositionWindow) set_window = nullptr;
  decltype(&::ImmSetCompositionFont) set_font = nullptr;
  decltype(&::ImmGetCompositionStringW) get_text = nullptr;
  decltype(&::ImmGetCompositionStringA) get_ansi_text = nullptr;

  /// Return true if the system has all functions.
  explicit operator bool() const {
    return get_context != nullptr && release_context != nullptr && set_window != nullptr && set_font != nullptr &&
           get_text != nullptr && get_ansi_text != nullptr;
  }
};

#ifdef _WIN32
/// Find the functions. Some versions of Windows do not have the library.
Functions find_functions() {
  const HMODULE library = ::LoadLibraryA("imm32.dll");
  Functions out;
  const auto find = [library](auto& function, const char* name) {
    using Pointer = std::remove_reference_t<decltype(function)>;
    function = library == nullptr ? nullptr : reinterpret_cast<Pointer>(reinterpret_cast<void*>(::GetProcAddress(library, name)));
  };
  find(out.get_context, "ImmGetContext");
  find(out.release_context, "ImmReleaseContext");
  find(out.set_window, "ImmSetCompositionWindow");
  find(out.set_font, sizeof(TCHAR) == 1 ? "ImmSetCompositionFontA" : "ImmSetCompositionFontW");
  find(out.get_text, "ImmGetCompositionStringW");
  find(out.get_ansi_text, "ImmGetCompositionStringA");
  return out;
}
#else
/// Return the functions of the portable layer.
Functions find_functions() {
  return {&::ImmGetContext, &::ImmReleaseContext, &::ImmSetCompositionWindow, &::ImmSetCompositionFont,
          &::ImmGetCompositionStringW, &::ImmGetCompositionStringA};
}
#endif

/// Return the functions, which stay the same while the program runs.
const Functions& functions() {
  static const Functions found = find_functions();
  return found;
}

/// Keeps the context of the input method of a window.
class Context {
 public:
  explicit Context(HWND window) : window_(window), handle_(functions() ? functions().get_context(window) : HIMC{}) {}
  ~Context() {
    if (handle_ != HIMC{}) {
      functions().release_context(window_, handle_);
    }
  }
  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;
  explicit operator bool() const { return handle_ != HIMC{}; }

  HIMC handle() const { return handle_; }
  /// Return the completed text.
  /// @tparam Char  The type of the characters.
  /// @param get    The function for this type.
  template <typename Char, typename Function>
  std::basic_string<Char> text(Function get) const {
    const LONG size = get(handle_, GCS_RESULTSTR, nullptr, 0);
    std::basic_string<Char> out(size > 0 ? static_cast<std::size_t>(size) / sizeof(Char) : 0, Char{});
    if (!out.empty()) {
      get(handle_, GCS_RESULTSTR, out.data(), static_cast<DWORD>(size));
    }
    return out;
  }

 private:
  HWND window_;
  HIMC handle_;
};

}  // namespace

void InputMethod::place(CPoint place, CFont& font) const {
  const Context context(window_.GetSafeHwnd());
  if (!context) {
    return;
  }
  COMPOSITIONFORM form{};
  form.dwStyle = CFS_POINT;
  form.ptCurrentPos = place;
  functions().set_window(context.handle(), &form);
  LOGFONT description{};
  font.GetLogFont(&description);
  functions().set_font(context.handle(), &description);
}

std::wstring InputMethod::result() const {
  const Context context(window_.GetSafeHwnd());
  if (!context) {
    return {};
  }
  // Windows 95 has only the function for the ANSI code page.
  std::wstring out = context.text<wchar_t>(functions().get_text);
  return out.empty() ? from_ansi(context.text<char>(functions().get_ansi_text)) : out;
}

}  // namespace openpcomm
