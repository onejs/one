#pragma once

#include "menu_record.h"

#include <utility>
#include <vector>

namespace peach_container {

inline std::optional<std::string> readMacString(Reader& in) {
  if (auto value = in.string()) return std::string(*value);
  return std::nullopt;
}

struct MacToolbarChoice {
  std::string id, label;
  std::optional<std::string> image, badgeText;
  std::optional<double> badgeCount, iconNode;
  bool disabled = false;
  bool operator==(const MacToolbarChoice&) const = default;
};

struct MacToolbarItem {
  enum class Kind { space, flexibleSpace, group, action, menu };
  Kind kind = Kind::action;
  MacToolbarChoice choice;
  std::optional<std::string> hint, accessibilityLabel;
  double selectedIndex = -1;
  std::vector<MacToolbarChoice> items;
  std::vector<MenuElement> menu;
  bool operator==(const MacToolbarItem&) const = default;
};

struct MacSearch {
  std::string key;
  std::optional<std::string> placeholder;
  bool autoFocus;
  bool operator==(const MacSearch&) const = default;
};

struct MacChrome {
  enum class Role { stack, tabs, split };
  Role role = Role::stack;
  std::optional<std::string> title, subtitle;
  bool headerHidden = false, backVisible = true;
  // the toolbar draws no backing of its own, as a transparent navigation bar
  bool headerTransparent = false;
  bool toggleSidebar = false, sidebarCollapsed = false;
  std::vector<MacToolbarItem> left, right;
  std::optional<MacSearch> search;
  std::optional<MacToolbarItem> tabs;
  bool tabsHidden = false;
  uint64_t activeScreenNode = 0;
  std::vector<uint64_t> screenNodes;
  bool operator==(const MacChrome&) const = default;
};

struct MacStack {
  struct Route { std::string key; uint64_t node; };
  MacChrome chrome;
  // a split detail column replaces its root in place, as a native split view does
  bool rootInPlace = false;
  std::vector<Route> routes;
};

struct MacSearchCommand {
  enum class Kind { focus, blur, setText, cancel, showCancel, hideCancel };
  Kind kind;
  std::string text;
};

struct MacSplit {
  uint64_t sidebar, content, sidebarHeader, middle;
  bool sidebarCollapsed, middleCollapsed;
  double sidebarWidth, minSidebarWidth, maxSidebarWidth, sidebarHeaderHeight;
  std::optional<MacChrome> chrome;
};

struct MacGlass {
  double radius;
  bool interactive;
};

struct MacControl {
  enum class Kind { button, segments, picker, toggle };
  enum class Role { automatic, tabs, valueSelection };
  enum class Distribution { fill, fillEqually, fillProportionally };
  enum class BezelStyle { push, glass };
  enum class BorderShape { automatic, capsule, roundedRectangle, circle };
  Kind kind;
  std::string title, systemImage;
  bool disabled = false, bordered = true, prominent = false;
  BezelStyle bezelStyle = BezelStyle::push;
  int64_t value = 0, acknowledged = 0, revision = 0;
  Role role = Role::automatic;
  Distribution distribution = Distribution::fill;
  BorderShape borderShape = BorderShape::automatic;
  std::vector<std::string> labels, systemImages;
};

struct MacTableList {
  struct Row {
    std::string key;
    bool selectable;
    bool operator==(const Row&) const = default;
  };
  double estimatedRowHeight;
  bool plain, controlled;
  std::optional<std::string> selectedKey;
  bool animated = false;
  std::optional<std::vector<Row>> rows;
};

inline MacToolbarChoice readMacToolbarChoice(Reader& in) {
  MacToolbarChoice out;
  out.id = in.stringOr("");
  out.label = in.stringOr("");
  out.image = readMacString(in);
  out.disabled = in.flag();
  out.badgeCount = in.optionalNumber();
  out.badgeText = readMacString(in);
  out.iconNode = in.optionalNumber();
  return out;
}

inline std::vector<MacToolbarChoice> readMacToolbarChoices(Reader& in) {
  std::vector<MacToolbarChoice> out;
  const auto count = in.count();
  for (uint32_t i = 0; i < count && in.ok(); ++i) out.push_back(readMacToolbarChoice(in));
  return out;
}

inline bool readMacToolbarItems(Reader& in, std::vector<MacToolbarItem>& out) {
  const auto count = in.count();
  for (uint32_t i = 0; i < count && in.ok(); ++i) {
    MacToolbarItem item;
    item.kind = MacToolbarItem::Kind(in.count());
    switch (item.kind) {
      case MacToolbarItem::Kind::space:
      case MacToolbarItem::Kind::flexibleSpace:
        break;
      case MacToolbarItem::Kind::group:
        item.choice.id = in.stringOr("");
        item.selectedIndex = in.number();
        item.items = readMacToolbarChoices(in);
        break;
      case MacToolbarItem::Kind::action:
      case MacToolbarItem::Kind::menu:
        item.choice = readMacToolbarChoice(in);
        item.hint = readMacString(in);
        item.accessibilityLabel = readMacString(in);
        if (item.kind == MacToolbarItem::Kind::menu) {
          const auto children = in.count();
          for (uint32_t child = 0; child < children && in.ok(); ++child)
            item.menu.push_back(readMenu(in));
        }
        break;
      default: return false;
    }
    out.push_back(std::move(item));
  }
  return in.ok();
}

inline bool macHandle(double value) {
  return value >= 0 && value <= 0x1fffffffffffff && std::trunc(value) == value;
}

inline std::optional<MacStack> readMacStack(Reader& in) {
  if (in.kind() != kMacStack) return std::nullopt;
  MacStack out;
  out.chrome.title = readMacString(in);
  out.chrome.subtitle = readMacString(in);
  out.chrome.headerHidden = in.flag();
  out.chrome.backVisible = in.flag();
  if (!readMacToolbarItems(in, out.chrome.left) || !readMacToolbarItems(in, out.chrome.right))
    return std::nullopt;
  if (in.flag()) out.chrome.search = MacSearch{std::string(in.stringOr("")), readMacString(in), in.flag()};
  out.rootInPlace = in.flag();
  const auto count = in.count();
  for (uint32_t i = 0; i < count && in.ok(); ++i) {
    const auto key = in.string();
    const auto node = in.number();
    if (!key || !macHandle(node) || node == 0) return std::nullopt;
    out.routes.push_back({std::string(*key), uint64_t(node)});
  }
  // trailing, so a host and a router from either side of this field still agree
  if (in.hasFields()) out.chrome.headerTransparent = in.flag();
  if (!in.ok() || out.routes.empty()) return std::nullopt;
  return out;
}

inline std::optional<MacSearchCommand> readMacSearchCommand(Reader& in) {
  if (in.kind() != kMacSearchCommand) return std::nullopt;
  const auto kind = in.count();
  std::string text(in.stringOr(""));
  in.number();  // sequence keeps successive imperative sends distinct
  if (!in.ok() || kind > uint32_t(MacSearchCommand::Kind::hideCancel)) return std::nullopt;
  return MacSearchCommand{MacSearchCommand::Kind(kind), std::move(text)};
}

inline std::optional<MacChrome> readMacTabs(Reader& in) {
  if (in.kind() != kMacTabs) return std::nullopt;
  MacChrome out;
  out.role = MacChrome::Role::tabs;
  out.toggleSidebar = in.flag();
  out.sidebarCollapsed = in.flag();
  if (in.flag()) {
    auto& group = out.tabs.emplace();
    group.kind = MacToolbarItem::Kind::group;
    group.selectedIndex = in.number();
    group.items = readMacToolbarChoices(in);
  }
  if (in.hasFields()) out.tabsHidden = in.flag();
  if (in.hasFields()) {
    out.activeScreenNode = uint64_t(in.number());
    const auto screenCount = in.count();
    out.screenNodes.reserve(screenCount);
    for (uint32_t i = 0; i < screenCount && in.ok(); ++i)
      out.screenNodes.push_back(uint64_t(in.number()));
  }
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<MacSplit> readMacSplit(Reader& in) {
  if (in.kind() != kMacSplit) return std::nullopt;
  const auto sidebar = in.number(), content = in.number(), header = in.number(), middle = in.number();
  if (!macHandle(sidebar) || !macHandle(content) || !macHandle(header) || !macHandle(middle))
    return std::nullopt;
  MacSplit out{uint64_t(sidebar), uint64_t(content), uint64_t(header), uint64_t(middle),
               in.flag(), in.flag(), in.number(), in.number(), in.number(), in.number(), {}};
  if (in.flag()) {
    auto& chrome = out.chrome.emplace();
    chrome.role = MacChrome::Role::split;
    chrome.sidebarCollapsed = out.sidebarCollapsed;
    if (!readMacToolbarItems(in, chrome.left)) return std::nullopt;
  }
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<MacGlass> readMacGlass(Reader& in) {
  if (in.kind() != kMacGlass) return std::nullopt;
  MacGlass out{in.number(), in.flag()};
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::vector<std::string> readMacStrings(Reader& in) {
  std::vector<std::string> values;
  const auto count = in.count();
  for (uint32_t i = 0; i < count && in.ok(); ++i) values.emplace_back(in.stringOr(""));
  return values;
}

inline std::optional<MacControl> readMacControl(Reader& in) {
  if (in.kind() != kMacControl) return std::nullopt;
  const auto kind = in.count();
  if (kind > uint32_t(MacControl::Kind::toggle)) return std::nullopt;
  MacControl out;
  out.kind = MacControl::Kind(kind);
  if (out.kind == MacControl::Kind::button) {
    out.title = in.stringOr("");
    out.systemImage = in.stringOr("");
    out.disabled = in.flag();
    out.bordered = in.flag();
    out.prominent = in.flag();
    const auto bezel = in.count(), shape = in.count();
    if (bezel > uint32_t(MacControl::BezelStyle::glass) ||
        shape > uint32_t(MacControl::BorderShape::circle)) return std::nullopt;
    out.bezelStyle = MacControl::BezelStyle(bezel);
    out.borderShape = MacControl::BorderShape(shape);
  } else {
    const auto value = in.number(), acknowledged = in.number(), revision = in.number();
    if (!(value >= -0x1fffffffffffff && value <= 0x1fffffffffffff) ||
        !macHandle(acknowledged) || !macHandle(revision)) return std::nullopt;
    out.value = int64_t(value);
    out.acknowledged = int64_t(acknowledged);
    out.revision = int64_t(revision);
    if (out.kind == MacControl::Kind::toggle) out.title = in.stringOr("");
    else {
      out.disabled = in.flag();
      out.role = MacControl::Role(in.count());
      out.distribution = MacControl::Distribution(in.count());
      out.borderShape = MacControl::BorderShape(in.count());
      out.labels = readMacStrings(in);
      out.systemImages = readMacStrings(in);
    }
  }
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<MacTableList> readMacTableList(Reader& in) {
  if (in.kind() != kMacTableList) return std::nullopt;
  MacTableList out{in.number(), in.flag(), in.flag(), readMacString(in), in.flag(), {}};
  if (in.hasFields()) {
    auto& rows = out.rows.emplace();
    const auto count = in.count();
    for (uint32_t i = 0; i < count && in.ok(); ++i)
      rows.push_back({std::string(in.stringOr("")), in.flag()});
  }
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<uint64_t> readMacAppKitView(Reader& in) {
  if (in.kind() != kMacAppKitView) return std::nullopt;
  const auto id = in.number();
  if (!in.ok() || !macHandle(id)) return std::nullopt;
  return uint64_t(id);
}

}  // namespace peach_container
