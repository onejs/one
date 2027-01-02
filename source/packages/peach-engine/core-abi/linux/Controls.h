#pragma once

#include "../peach_core_mount.h"
#include "../native/DesktopFieldStyle.h"
#include "../../native/core/containers/desktop_record.h"

#include <gtk/gtk.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach::linux_host {

class Controls {
 public:
  using TextStyle = peach::desktop::FieldStyle;
  // an entry with children is a submenu, or a section when inlined
  struct MenuEntry {
    std::string label;
    bool disabled = false, inlined = false;
    std::optional<bool> checked;
    std::optional<std::vector<MenuEntry>> children;
  };
  struct Props {
    std::optional<std::string> text;
    std::string placeholder, label, submitBehavior, keyboardType, autoCapitalize;
    std::optional<bool> spellCheck;
    int eventCount = 0, domRevision = 0, maxLength = -1, rows = 0;
    bool multiline = false, editable = true, disabled = false, secure = false, autoFocus = false;
    bool showSoftInput = true;
    TextStyle style;
  };
  struct Event {
    std::string text;
    int eventCount, start, end;
    std::string_view key;
    GdkModifierType modifiers;
  };
  using Emit = std::function<void(peach_node, std::string_view, const Event&)>;

  Controls();
  ~Controls();
  void attach(GtkFixed* layer, GtkWidget* canvas);
  void detach();
  void systemFontChanged();
  void configure(peach_node node, const Props& props);
  void removeInput(peach_node node);
  void command(peach_node node, std::string_view name, int count,
      const std::optional<std::string>& text, int start, int end);
  bool fill(peach_node node, const std::string& value);
  // `elsewhere` holds the subtrees drawn in another surface or layer
  void layout(peach_core* core, peach_surface surface, peach_node dialog, std::span<const peach_node> elsewhere);
  void toggle(peach_node node, bool value, bool disabled, const std::string& label, const std::string& hint);
  void checkable(peach_node node, const peach_container::DomCheckable& field);
  void removeToggle(peach_node node);
  void select(peach_node node, const peach_container::DomSelect& field);
  void spinner(peach_node node, bool animating, bool hidesWhenStopped, bool large,
      std::optional<uint32_t> color);
  void menu(peach_node node, const std::string& label, const std::string& description, bool enabled,
      const std::vector<MenuEntry>& entries);
  void setDropEnabled(peach_node node, bool enabled);
  int intrinsicSize(peach_node node) const;
  void terminal(peach_node node, bool inputEnabled, const std::string& foreground,
      const std::string& background);
  void terminalFeed(peach_node node, std::span<const uint8_t> bytes);
  // a one/ui WebView: a page's uri, or a document with its base uri, and a script run at
  // document end
  struct WebPage {
    std::string uri, html, base, script;
    bool operator==(const WebPage&) const = default;
  };
  void iframe(peach_node node, const std::string& html, const std::string& title,
      bool software);
  void webView(peach_node node, WebPage page, bool software);
  void webViewCommand(peach_node node, std::string_view command, const std::string& argument);
  void removeIFrame(peach_node node);
  bool iframeOwnsFocus() const;
  GtkWidget* accessibilityPeer(peach_node node) const;
  bool composing(peach_node node) const;
  bool contains(peach_node node) const { return fields_.contains(node) || toggles_.contains(node) || spinners_.contains(node) || terminals_.contains(node) || menus_.contains(node) || selects_.contains(node); }

  Emit emit;
  std::function<void(peach_node, int)> menuSelected;
  std::function<void(peach_node, const std::vector<std::string>&)> filesDropped;
  std::function<void(peach_node, bool)> toggleChanged;
  std::function<void(peach_node, std::string_view)> terminalInput;
  std::function<void(peach_node, int, int)> terminalViewport;
  std::function<void(peach_node, const char*, std::string)> containerEvent;
  // a WebView event and its json payload, as PeachWebView sends them on apple
  std::function<void(peach_node, const char*, std::string)> webViewEvent;

 private:
  struct Field;
  struct Toggle;
  struct Spinner;
  struct Terminal;
  struct Menu;
  struct Select;
  struct IFrame;
  struct IFrameSpec {
    std::string html, title;
    bool software;
    std::optional<WebPage> page;
  };
  GtkFixed* layer_ = nullptr;
  GtkWidget* canvas_ = nullptr;
  peach_node pendingFocus_ = PEACH_NODE_NONE;
  std::map<peach_node, std::unique_ptr<Field>> fields_;
  std::map<peach_node, std::unique_ptr<Toggle>> toggles_;
  std::map<peach_node, std::unique_ptr<Spinner>> spinners_;
  std::map<peach_node, std::unique_ptr<Terminal>> terminals_;
  std::map<peach_node, std::unique_ptr<Menu>> menus_;
  std::map<peach_node, std::unique_ptr<Select>> selects_;
  std::map<peach_node, std::unique_ptr<IFrame>> iframes_;
  std::map<peach_node, IFrameSpec> pendingIFrames_;
};

}  // namespace peach::linux_host
