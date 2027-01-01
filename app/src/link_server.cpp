// SPDX-License-Identifier: AGPL-3.0-only
#ifdef _WIN32

#include "link_server.h"

#include <algorithm>
#include <cstdio>

#include "text.h"

namespace openpcomm {

namespace {

constexpr const char* kService = "OpenPCOMM";

/// A name that DDE knows while the object exists.
class DdeName {
 public:
  /// @param instance  The instance from DdeInitialize.
  /// @param text      The name.
  DdeName(DWORD instance, const std::string& text)
      : instance_(instance), handle_(::DdeCreateStringHandleA(instance, text.c_str(), CP_WINANSI)) {}
  ~DdeName() { ::DdeFreeStringHandle(instance_, handle_); }
  DdeName(const DdeName&) = delete;
  DdeName& operator=(const DdeName&) = delete;
  operator HSZ() const { return handle_; }

 private:
  DWORD instance_;
  HSZ handle_;
};

/// Return a table as text, with a tab between two cells.
std::string tab_text(const Table& table) {
  std::string out;
  for (const auto& row : table) {
    for (std::size_t i = 0; i < row.size(); ++i) {
      out += i == 0 ? "" : "\t";
      if (const double* number = std::get_if<double>(&row[i])) {
        char digits[32];
        std::snprintf(digits, sizeof digits, "%.15g", *number);
        out += digits;
      } else if (const auto* text = std::get_if<std::string>(&row[i])) {
        out += *text;
      }
    }
    out += "\r\n";
  }
  return to_ansi(to_wide(out));
}

}  // namespace

LinkServer& LinkServer::instance() {
  static LinkServer server;
  return server;
}

LinkServer::~LinkServer() {
  if (instance_ != 0) {
    ::DdeUninitialize(instance_);
  }
}

/// Start DDE, if it does not operate yet.
bool LinkServer::start() {
  if (instance_ != 0) {
    return true;
  }
  constexpr DWORD kFlags = APPCLASS_STANDARD | CBF_FAIL_EXECUTES | CBF_FAIL_POKES | CBF_SKIP_ALLNOTIFICATIONS;
  if (::DdeInitializeA(&instance_, on_event, kFlags, 0) != DMLERR_NO_ERROR) {
    instance_ = 0;
    return false;
  }
  const DdeName service(instance_, kService);
  return ::DdeNameService(instance_, service, nullptr, DNS_REGISTER) != nullptr;
}

std::string LinkServer::add(const std::string& topic, const std::string& item, std::function<Table()> read) {
  if (!start()) {
    return {};
  }
  Table now = read();
  items_[{topic, item}] = {std::move(read), std::move(now)};
  // Two zeros are at the end. The clipboard adds the second one.
  return std::string(kService) + '\0' + topic + '\0' + item + '\0';
}

void LinkServer::update(const std::string& topic) {
  for (auto& [name, item] : items_) {
    if (name.first != topic) {
      continue;
    }
    if (Table now = item.read(); now != item.last) {
      item.last = std::move(now);
      ::DdePostAdvise(instance_, DdeName(instance_, name.first), DdeName(instance_, name.second));
    }
  }
}

void LinkServer::remove(const std::string& topic) {
  std::erase_if(items_, [&topic](const auto& entry) { return entry.first.first == topic; });
}

/// Return the text of a name.
std::string LinkServer::text_of(HSZ name) const {
  char text[256] = "";
  ::DdeQueryStringA(instance_, name, text, sizeof text, CP_WINANSI);
  return text;
}

/// Answer a different program.
/// @param type    The type of the request.
/// @param format  The format of the clipboard for the answer.
HDDEDATA LinkServer::answer(UINT type, UINT format, HSZ topic, HSZ item) {
  const auto yes = [](bool value) { return reinterpret_cast<HDDEDATA>(static_cast<ULONG_PTR>(value)); };
  // DDE does not see the case of letters.
  const auto same = [](const std::string& a, const std::string& b) { return lstrcmpiA(a.c_str(), b.c_str()) == 0; };
  const std::string topic_name = text_of(topic), item_name = text_of(item);
  if (type == XTYP_CONNECT) {
    // For this type, the item is the name of the program.
    return yes(same(item_name, kService) && std::ranges::any_of(items_, [&](const auto& entry) {
      return same(entry.first.first, topic_name);
    }));
  }
  const auto found = std::ranges::find_if(items_, [&](const auto& entry) {
    return same(entry.first.first, topic_name) && same(entry.first.second, item_name);
  });
  if (found == items_.end() || (format != CF_TEXT && format != CF_SYLK)) {
    return nullptr;
  }
  if (type == XTYP_ADVSTART) {
    return yes(true);
  }
  if (type != XTYP_REQUEST && type != XTYP_ADVREQ) {
    return nullptr;
  }
  const Table table = found->second.read();
  std::string text = format == CF_SYLK ? to_sylk(table) : tab_text(table);
  const DdeName name(instance_, item_name);
  return ::DdeCreateDataHandle(instance_, reinterpret_cast<BYTE*>(text.data()), static_cast<DWORD>(text.size() + 1), 0,
                               name, format, 0);
}

HDDEDATA CALLBACK LinkServer::on_event(UINT type, UINT format, HCONV, HSZ topic, HSZ item, HDDEDATA, ULONG_PTR,
                                       ULONG_PTR) {
  return instance().answer(type, format, topic, item);
}

}  // namespace openpcomm

#endif
