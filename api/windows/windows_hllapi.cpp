// SPDX-License-Identifier: AGPL-3.0-only
#include "windows_hllapi.h"

namespace openpcomm {

const PcCodePage& WindowsHllapi::code_page() const {
  constexpr int kWestern = 1252;
  static const PcCodePage* const page = [] {
    const PcCodePage* const own = PcCodePage::find(static_cast<int>(GetACP()));
    return own == nullptr || own->number() == PcCodePage::kUtf8 ? PcCodePage::find(kWestern) : own;
  }();
  return *page;
}

HllapiSystem::Event WindowsHllapi::make_event() {
  Event out;
  // Windows uses only the low 32 bits of a handle.
  out.handle = static_cast<std::uint32_t>(reinterpret_cast<ULONG_PTR>(make_shared_event(out.name)));
  return out;
}

void WindowsHllapi::post(std::uint64_t window, std::uint32_t message, std::uint64_t wparam, std::uint32_t lparam) {
  PostMessageA(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(window)), message, static_cast<WPARAM>(wparam),
               static_cast<LPARAM>(lparam));
}

std::uint32_t WindowsHllapi::allocate(std::size_t size) {
#ifdef _WIN64
  // The data string has only 32 bits for the address.
  constexpr ULONG_PTR kFirst = 0x10000000, kLast = 0xf0000000, kStep = 0x10000;
  for (ULONG_PTR place = kFirst; place < kLast; place += kStep) {
    if (VirtualAlloc(reinterpret_cast<void*>(place), size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != nullptr) {
      return static_cast<std::uint32_t>(place);
    }
  }
  return 0;
#else
  return reinterpret_cast<std::uint32_t>(VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#endif
}

}  // namespace openpcomm
