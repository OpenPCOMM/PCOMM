// SPDX-License-Identifier: AGPL-3.0-only
#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <fstream>

#include "openpcomm/library.h"
#include "openpcomm/sna_pcap.h"

#if (defined(__APPLE__) || defined(__FreeBSD__)) && __has_include(<ifaddrs.h>)
#define OPENPCOMM_BSD_ADAPTERS
#include <ifaddrs.h>
// clang-format off
#include <sys/types.h>  // The next file needs it on Mac OS X 10.4.
#include <net/if_dl.h>
// clang-format on
#include <sys/socket.h>
#endif

namespace openpcomm::sna {

namespace {

constexpr std::size_t kErrorSize = 256;
constexpr int kSnapshot = 1600, kReadTime = 1, kEthernet = 1;
constexpr int kLoopbackFlag = 1;

// The structures of the library, from its public manual pages.
/// The time and the lengths of a frame.
struct FrameHeader {
#ifdef _WIN32
  std::int32_t seconds, microseconds;
#else
  long seconds, microseconds;
#endif
  std::uint32_t captured, length;
};
/// An entry in the list of adapters.
struct AdapterEntry {
  AdapterEntry* next;
  char* name;
  char* description;
  void* addresses;
  std::uint32_t flags;
};
/// A filter program.
struct FilterProgram {
  unsigned length;
  void* instructions;
};

}  // namespace

/// The functions of the library.
struct PcapApi {
  void* (*open_live)(const char*, int, int, int, char*) = nullptr;
  void (*close)(void*) = nullptr;
  int (*set_nonblock)(void*, int, char*) = nullptr;
  int (*datalink)(void*) = nullptr;
  int (*next_ex)(void*, FrameHeader**, const std::uint8_t**) = nullptr;
  int (*send_packet)(void*, const std::uint8_t*, int) = nullptr;
  int (*compile)(void*, FilterProgram*, const char*, int, std::uint32_t) = nullptr;
  int (*set_filter)(void*, FilterProgram*) = nullptr;
  void (*free_code)(FilterProgram*) = nullptr;
  int (*find_all)(AdapterEntry**, char*) = nullptr;
  void (*free_all)(AdapterEntry*) = nullptr;
  const char* (*get_error)(void*) = nullptr;
  bool good = false;

  /// Return the functions. The first call loads the library.
  static const PcapApi& get() {
    static const PcapApi api = load();
    return api;
  }

 private:
  static PcapApi load();
};

PcapApi PcapApi::load() {
#ifdef _WIN32
  // Npcap has a folder of its own, which is not in the usual search path.
  char folder[MAX_PATH] = {};
  const UINT length = GetSystemDirectoryA(folder, MAX_PATH);
  const std::string npcap = std::string(folder, length) + "\\Npcap\\";
  const Library packet((npcap + "Packet.dll").c_str());
  const std::array<std::string, 2> names = {npcap + "wpcap.dll", "wpcap.dll"};
#elif defined(__APPLE__)
  const std::array<std::string, 1> names = {"/usr/lib/libpcap.A.dylib"};
#else
  const std::array<std::string, 3> names = {"libpcap.so.0.8", "libpcap.so.1", "libpcap.so"};
#endif
  PcapApi api;
  for (const std::string& name : names) {
    const Library library(name.c_str());
    if (!library.loaded()) {
      continue;
    }
    api.good = library.get(api.open_live, "pcap_open_live") && library.get(api.close, "pcap_close") &&
               library.get(api.set_nonblock, "pcap_setnonblock") && library.get(api.datalink, "pcap_datalink") &&
               library.get(api.next_ex, "pcap_next_ex") && library.get(api.send_packet, "pcap_sendpacket") &&
               library.get(api.compile, "pcap_compile") && library.get(api.set_filter, "pcap_setfilter") &&
               library.get(api.free_code, "pcap_freecode") && library.get(api.find_all, "pcap_findalldevs") &&
               library.get(api.free_all, "pcap_freealldevs") && library.get(api.get_error, "pcap_geterr");
    if (api.good) {
      break;
    }
  }
  return api;
}

namespace {

#ifdef _WIN32
/// The start of an entry in the list of GetAdaptersInfo.
struct AdapterInfo {
  AdapterInfo* next;
  DWORD index;
  char name[260];
  char description[132];
  UINT address_length;
  BYTE address[8];
};
#endif

/// Return the address of an adapter.
/// @param name  The name for the library.
std::optional<MacAddress> address_of(const std::string& name) {
#ifdef _WIN32
  // Windows 95 does not have this library.
  DWORD(WINAPI * get_info)(void*, ULONG*) = nullptr;
  const Library library("iphlpapi.dll");
  ULONG size = 0;
  if (!library.get(get_info, "GetAdaptersInfo") || get_info(nullptr, &size) != ERROR_BUFFER_OVERFLOW) {
    return std::nullopt;
  }
  std::vector<std::uint64_t> buffer(size / sizeof(std::uint64_t) + 1);
  if (get_info(buffer.data(), &size) != ERROR_SUCCESS) {
    return std::nullopt;
  }
  for (const auto* item = reinterpret_cast<const AdapterInfo*>(buffer.data()); item != nullptr; item = item->next) {
    // The name for the library has a prefix.
    if (name.ends_with(item->name) && item->address_length == 6) {
      MacAddress out{};
      std::copy_n(item->address, out.size(), out.begin());
      return out;
    }
  }
  return std::nullopt;
#elif defined(OPENPCOMM_BSD_ADAPTERS)
  std::optional<MacAddress> out;
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) {
    return out;
  }
  for (const ifaddrs* item = list; item != nullptr && !out; item = item->ifa_next) {
    if (item->ifa_addr == nullptr || item->ifa_addr->sa_family != AF_LINK || name != item->ifa_name) {
      continue;
    }
    sockaddr_dl link;
    std::memcpy(&link, item->ifa_addr, sizeof link);
    if (link.sdl_alen == 6) {
      out.emplace();
      std::memcpy(out->data(), reinterpret_cast<const char*>(item->ifa_addr) + offsetof(sockaddr_dl, sdl_data) + link.sdl_nlen,
                  out->size());
    }
  }
  freeifaddrs(list);
  return out;
#else
  std::ifstream file("/sys/class/net/" + name + "/address");
  std::string text;
  std::getline(file, text);
  return read_mac_address(text);
#endif
}

}  // namespace

bool PcapPort::available() { return PcapApi::get().good; }

std::vector<PcapPort::Adapter> PcapPort::adapters() {
  std::vector<Adapter> out;
  const PcapApi& api = PcapApi::get();
  std::array<char, kErrorSize> error{};
  AdapterEntry* list = nullptr;
  if (!api.good || api.find_all(&list, error.data()) != 0) {
    return out;
  }
  for (const AdapterEntry* item = list; item != nullptr; item = item->next) {
    // The library also has entries that are not adapters. They have no
    // address, but an old Windows cannot tell the address.
#ifdef _WIN32
    const bool is_adapter = true;
#else
    const bool is_adapter = address_of(item->name).has_value();
#endif
    if (is_adapter && (item->flags & kLoopbackFlag) == 0) {
      out.push_back({item->name, item->description != nullptr ? item->description : item->name});
    }
  }
  api.free_all(list);
  return out;
}

PcapPort::PcapPort(std::string name, std::optional<MacAddress> address) : name_(std::move(name)), address_(address) {}

void PcapPort::open() {
  close();
  const PcapApi& api = PcapApi::get();
  if (!api.good) {
#ifdef _WIN32
    set_state(LinkState::Failed, "SNA on Ethernet needs the program Npcap or WinPcap.");
#else
    set_state(LinkState::Failed, "SNA on Ethernet needs the library libpcap.");
#endif
    return;
  }
  const std::optional<MacAddress> adapter = address_of(name_);
  if (!address_) {
    address_ = adapter;
  }
  if (!address_) {
    set_state(LinkState::Failed, "The address of the network adapter is not known. Type an address.");
    return;
  }
  // The adapter must give all frames if its own address is different.
  std::array<char, kErrorSize> error{};
  handle_ = api.open_live(name_.c_str(), kSnapshot, address_ != adapter ? 1 : 0, kReadTime, error.data());
  if (handle_ == nullptr) {
    set_state(LinkState::Failed, error.data());
    return;
  }
  if (api.datalink(handle_) != kEthernet) {
    fail("The network adapter does not have the form of Ethernet.");
    return;
  }
  // Only frames of IEEE 802.3, which have a length and not a type.
  const std::string filter = "ether dst " + to_text(*address_) + " and ether[12:2] <= 1500";
  FilterProgram program{};
  const bool good = api.compile(handle_, &program, filter.c_str(), 1, 0) == 0 && api.set_filter(handle_, &program) == 0 &&
                    api.set_nonblock(handle_, 1, error.data()) == 0;
  api.free_code(&program);
  if (!good) {
    fail(api.get_error(handle_));
    return;
  }
  set_state(LinkState::Open);
}

/// Release the adapter and tell the error.
/// @param error  The text. It can be in the memory of the library.
void PcapPort::fail(const std::string& error) {
  const std::string text = error;
  close();
  set_state(LinkState::Failed, text);
}

void PcapPort::close() {
  if (handle_ != nullptr) {
    PcapApi::get().close(handle_);
    handle_ = nullptr;
  }
  set_state(LinkState::Closed);
}

std::vector<Bytes> PcapPort::poll() {
  std::vector<Bytes> out;
  if (handle_ == nullptr) {
    return out;
  }
  const PcapApi& api = PcapApi::get();
  FrameHeader* header = nullptr;
  const std::uint8_t* data = nullptr;
  int result = 0;
  while ((result = api.next_ex(handle_, &header, &data)) == 1) {
    out.emplace_back(data, data + header->captured);
  }
  if (result < 0) {
    fail(api.get_error(handle_));
  }
  return out;
}

void PcapPort::send(ByteView frame) {
  if (handle_ != nullptr && PcapApi::get().send_packet(handle_, frame.data(), static_cast<int>(frame.size())) != 0) {
    fail(PcapApi::get().get_error(handle_));
  }
}

}  // namespace openpcomm::sna
