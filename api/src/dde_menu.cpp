// SPDX-License-Identifier: AGPL-3.0-only
// The DDE conversation about the menu of a session window.
#include <deque>

#include "dde_data.h"
#include "openpcomm/ascii.h"
#include "openpcomm/dde_topic.h"

namespace openpcomm {

namespace {

/// A program makes a popup menu, puts it in the menu bar, and learns which
/// command the user selected.
class MenuTopic : public DdeTopic {
 public:
  MenuTopic(DdeSystem& system, std::unique_ptr<DdeMenu> menu, bool old) : DdeTopic(system), menu_(std::move(menu)), old_(old) {
    menu_->set_select_handler([this](std::uint32_t command) {
      if (has_links()) {
        selected_.push_back(command);
      }
    });
  }
  ~MenuTopic() override {
    if (menu_->active()) {
      menu_->enable(true);
    }
  }

  bool ended() override { return !menu_->active(); }
  void answered(const std::string& item) override {
    DdeTopic::answered(item);
    menu_->enable(true);
  }

 protected:
  DdeAnswer get(const DdeItem& item, int format) override;
  int set(const DdeItem& item, int format, ByteView data) override;
  int start(Link& link) override {
    return link.item.name != "SELECTMENU" ? kDdeError : link.format != kDdeStructure ? kDdeBadFormat : kDdeOk;
  }
  void stop(const Link&) override {
    selected_.clear();
    menu_->enable(true);
  }
  std::optional<Bytes> next(Link& link) override;

 private:
  std::unique_ptr<DdeMenu> menu_;
  bool old_;
  std::deque<std::uint32_t> selected_;  ///< The commands that the program did not get.
};

DdeAnswer MenuTopic::get(const DdeItem& item, int format) {
  if (format != kDdeStructure) {
    return {kDdeBadFormat};
  }
  const std::uint32_t menu = item.name == "CREATEMENU" ? menu_->create() : 0;
  return menu == 0 ? DdeAnswer{kDdeError} : DdeAnswer{kDdeOk, DdeWriter().wide(menu, old_).take()};
}

int MenuTopic::set(const DdeItem& item, int format, ByteView data) {
  constexpr int kBadParameter = 1, kSeparator = 0x800, kByPosition = 0x400;
  if (item.name != "CHANGEMENU") {
    return kDdeError;
  }
  if (format != kDdeStructure) {
    return kDdeBadFormat;
  }
  using enum DdeMenuChange::Kind;
  static constexpr std::pair<int, DdeMenuChange::Kind> kKinds[] = {
      {0, Insert}, {0x80, Change}, {0x100, Append}, {0x200, Delete}, {0x1000, Remove}};

  DdeMenuChange change;
  DdeReader reader(data, old_);
  change.menu = reader.wide();
  // The old structure has these two numbers in the opposite order.
  const auto first = reader.wide();
  const auto second = static_cast<std::uint32_t>(reader.word());
  change.place = old_ ? first : second;
  change.command = old_ ? second : first;
  const int operation = reader.word(), flags = reader.word();
  const auto kind = std::ranges::find(kKinds, operation, &std::pair<int, DdeMenuChange::Kind>::first);
  if (!reader.good() || kind == std::end(kKinds)) {
    return kBadParameter;
  }
  change.kind = kind->second;
  change.by_position = (flags & kByPosition) != 0;
  change.separator = (flags & kSeparator) != 0;
  change.state = flags & (DdeMenuChange::kGrayed | DdeMenuChange::kDisabled | DdeMenuChange::kChecked |
                          DdeMenuChange::kBarBreak | DdeMenuChange::kBreak);
  change.text = reader.text();
  return menu_->change(change) ? kDdeOk : kBadParameter;
}

/// Tell the program about one command. The user can continue after the
/// program answered.
std::optional<Bytes> MenuTopic::next(Link& link) {
  if (selected_.empty()) {
    return std::nullopt;
  }
  const int command = static_cast<int>(selected_.front());
  selected_.pop_front();
  menu_->enable(!link.wants_answer);
  return DdeWriter().word(command).take();
}

}  // namespace

std::optional<char> dde_menu_session(std::string_view topic) {
  for (const std::string_view name : {"3270menus", "5250menus"}) {
    if (topic.size() == name.size() + 1 && ascii::same(topic.substr(0, name.size()), name)) {
      const char letter = ascii::lower(topic.back());
      if (letter >= 'a' && letter <= 'z') {
        return static_cast<char>(letter - 32);
      }
    }
  }
  return std::nullopt;
}

std::unique_ptr<DdeTopic> make_dde_menu_topic(DdeSystem& system, std::unique_ptr<DdeMenu> menu, bool old) {
  return std::make_unique<MenuTopic>(system, std::move(menu), old);
}

}  // namespace openpcomm
