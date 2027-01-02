#include "SystemHeaders.h"

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Provider.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.Web.WebView2.Core.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "Controls.h"
#include "../text/desktop_fonts.h"
#include "../keyboard/pc_key.h"
#include "../../native/core/utf.h"
#include "../peach_core_mount.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace peach::windows_host {
using namespace winrt;
using namespace Microsoft::UI;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
namespace islandInput = Microsoft::UI::Input;
namespace xamlInput = Microsoft::UI::Xaml::Input;

bool translateWin32Key(unsigned virtualKey, unsigned scanCode, bool extended, TranslatedKey& out) {
  BYTE state[256];
  if (!GetKeyboardState(state)) return false;
  const auto down = [&](int key) { return (state[key] & 0x80) != 0; };
  out.modifiers = (down(VK_SHIFT) ? PEACH_KEY_SHIFT : 0) |
      (down(VK_CONTROL) ? PEACH_KEY_CONTROL : 0) |
      (down(VK_MENU) ? PEACH_KEY_ALT : 0) |
      (down(VK_LWIN) || down(VK_RWIN) ? PEACH_KEY_META : 0) |
      (state[VK_CAPITAL] & 1 ? PEACH_KEY_CAPS_LOCK : 0);
  out.translated.clear();
  out.key = {};
  out.code = extended ? "" : peach::input::pcKeyCode(scanCode);
  switch (virtualKey) {
    case VK_TAB: out.key = "Tab"; break;
    case VK_ESCAPE: out.key = "Escape"; break;
    case VK_RETURN: out.key = "Enter"; out.code = extended ? "NumpadEnter" : "Enter"; break;
    case VK_SPACE: out.key = " "; out.code = "Space"; break;
    case VK_LEFT: out.key = "ArrowLeft"; break;
    case VK_RIGHT: out.key = "ArrowRight"; break;
    case VK_UP: out.key = "ArrowUp"; break;
    case VK_DOWN: out.key = "ArrowDown"; break;
    case VK_HOME: out.key = "Home"; break;
    case VK_END: out.key = "End"; break;
    case VK_PRIOR: out.key = "PageUp"; break;
    case VK_NEXT: out.key = "PageDown"; break;
    case VK_INSERT: out.key = "Insert"; break;
    case VK_DELETE: out.key = "Delete"; break;
    case VK_BACK: out.key = "Backspace"; break;
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: out.key = "Shift"; break;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL:
      out.key = "Control"; out.code = extended ? "ControlRight" : "ControlLeft"; break;
    case VK_MENU: case VK_LMENU: case VK_RMENU:
      out.key = "Alt"; out.code = extended ? "AltRight" : "AltLeft"; break;
    case VK_LWIN: out.key = "Meta"; out.code = "MetaLeft"; break;
    case VK_RWIN: out.key = "Meta"; out.code = "MetaRight"; break;
    case VK_APPS: out.key = "ContextMenu"; break;
    case VK_CAPITAL: out.key = "CapsLock"; break;
    case VK_NUMLOCK: out.key = "NumLock"; break;
    case VK_SCROLL: out.key = "ScrollLock"; break;
    case VK_PAUSE: out.key = out.code = "Pause"; break;
    case VK_SNAPSHOT: out.key = out.code = "PrintScreen"; break;
    case VK_DIVIDE: out.key = "/"; out.code = "NumpadDivide"; break;
    default: {
      if (virtualKey >= VK_F1 && virtualKey <= VK_F24) {
        out.translated = "F" + std::to_string(virtualKey - VK_F1 + 1);
        out.key = out.code = out.translated;
        break;
      }
      // keep AltGr but don't turn shortcuts into control characters. bit 2
      // leaves dead-key state for the system's text input dispatch.
      if (!down(VK_RMENU)) state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_RCONTROL] = 0;
      wchar_t characters[16];
      const int count = ToUnicodeEx(virtualKey, scanCode, state, characters,
          int(std::size(characters)), 4, GetKeyboardLayout(0));
      if (!count) return false;
      out.translated = count < 0 ? "Dead" : winrt::to_string(std::wstring_view(characters, count));
      out.key = out.translated;
      break;
    }
  }
  if (out.code.empty() && out.translated.empty()) out.code = out.key;
  return true;
}

// a TextBox keeps each line break as \r, and the page holds \n
static hstring textOf(const TextBox& field) {
  std::wstring text(field.Text());
  std::replace(text.begin(), text.end(), L'\r', L'\n');
  return hstring(text);
}

static uint8_t colorByte(double channel) {
  return static_cast<uint8_t>(std::clamp(int(std::lround(channel * 255.0)), 0, 255));
}

static Media::SolidColorBrush solidBrush(const peach::desktop::FieldColor& color) {
  return Media::SolidColorBrush(Windows::UI::Color{
      colorByte(color.a), colorByte(color.r), colorByte(color.g), colorByte(color.b)});
}

static bool applyResourceBrush(const ResourceDictionary& resources,
    std::initializer_list<const wchar_t*> keys, const std::optional<peach::desktop::FieldColor>& color) {
  bool changed = false;
  if (color) {
    const auto brush = solidBrush(*color);
    for (const wchar_t* key : keys) {
      resources.Insert(box_value(hstring(key)), brush);
      changed = true;
    }
  } else {
    for (const wchar_t* key : keys) {
      const auto boxed = box_value(hstring(key));
      if (resources.HasKey(boxed)) {
        resources.Remove(boxed);
        changed = true;
      }
    }
  }
  return changed;
}

static void refreshThemeResources(const FrameworkElement& element) {
  // re-evaluate ThemeResource bindings inside the WinUI control template
  element.RequestedTheme(ElementTheme::Dark);
  element.RequestedTheme(ElementTheme::Light);
  element.RequestedTheme(ElementTheme::Default);
}

static std::optional<hstring> jsonString(const Windows::Data::Json::JsonObject& object, const wchar_t* key) {
  if (!object.HasKey(key)) return std::nullopt;
  const auto value = object.GetNamedValue(key);
  if (value.ValueType() != Windows::Data::Json::JsonValueType::String) return std::nullopt;
  return value.GetString();
}

static std::optional<double> jsonNumber(const Windows::Data::Json::JsonObject& object, const wchar_t* key) {
  if (!object.HasKey(key)) return std::nullopt;
  const auto value = object.GetNamedValue(key);
  if (value.ValueType() != Windows::Data::Json::JsonValueType::Number) return std::nullopt;
  const double number = value.GetNumber();
  return std::isfinite(number) ? std::optional(number) : std::nullopt;
}

static bool jsonBool(const Windows::Data::Json::JsonObject& object, const wchar_t* key, bool fallback) {
  if (!object.HasKey(key)) return fallback;
  const auto value = object.GetNamedValue(key);
  return value.ValueType() == Windows::Data::Json::JsonValueType::Boolean ? value.GetBoolean() : fallback;
}

static std::optional<peach::desktop::FieldColor> jsonArgb(
    const Windows::Data::Json::JsonObject& object, const wchar_t* key) {
  const auto value = jsonNumber(object, key);
  if (!value || *value < -2147483648.0 || *value > 4294967295.0) return std::nullopt;
  return peach::desktop::FieldColor::fromArgb(static_cast<uint32_t>(static_cast<int64_t>(*value)));
}

static peach::desktop::FieldStyle parseAuthoredStyle(const Windows::Data::Json::JsonObject& props) {
  peach::desktop::FieldStyle style;
  if (props.HasKey(L"style")) {
    const auto raw = props.GetNamedValue(L"style");
    if (raw.ValueType() == Windows::Data::Json::JsonValueType::Object) {
      const auto styleObj = raw.GetObject();
      if (const auto family = jsonString(styleObj, L"fontFamily")) style.family = to_string(*family);
      if (const auto align = jsonString(styleObj, L"textAlign")) style.align = to_string(*align);
      if (const auto weight = jsonString(styleObj, L"fontWeight"))
        style.weight = peach::desktop::parseCssFontWeight(to_string(*weight));
      else if (const auto weightNum = jsonNumber(styleObj, L"fontWeight"))
        style.weight = int(std::lround(*weightNum));
      if (const auto slant = jsonString(styleObj, L"fontStyle")) style.italic = *slant == L"italic";
      if (const auto spacing = jsonNumber(styleObj, L"letterSpacing")) style.letterSpacing = *spacing;
      if (const auto size = jsonNumber(styleObj, L"fontSize")) style.size = *size;
      if (const auto color = jsonArgb(styleObj, L"color")) style.color = *color;
      else if (const auto text = jsonString(styleObj, L"color")) style.colorText = to_string(*text);
    }
  }
  style.placeholder = jsonArgb(props, L"placeholderTextColor");
  style.caret = jsonArgb(props, L"cursorColor");
  style.selection = jsonArgb(props, L"selectionColor");
  return style;
}

static Windows::Data::Json::JsonObject editorPayload(const FrameworkElement& element,
    const hstring& kind, uint32_t eventCount) {
  using namespace Windows::Data::Json;
  JsonObject event;
  const hstring value = kind == L"password" ? element.as<PasswordBox>().Password() : textOf(element.as<TextBox>());
  event.SetNamedValue(L"text", JsonValue::CreateStringValue(value));
  event.SetNamedValue(L"eventCount", JsonValue::CreateNumberValue(eventCount));
  return event;
}

static void configureKeyboard(const auto& field, const Windows::Data::Json::JsonObject& props, bool secure) {
  using Name = xamlInput::InputScopeNameValue;
  field.PreventKeyboardDisplayOnProgrammaticFocus(!props.GetNamedBoolean(L"showSoftInputOnFocus", true));
  const auto keyboard = jsonString(props, L"keyboardType").value_or(L"");
  Name name = Name::Default;
  if (secure) name = keyboard == L"number-pad" ? Name::NumericPin : Name::Password;
  else if (keyboard == L"number-pad") name = Name::Digits;
  else if (keyboard == L"decimal-pad" || keyboard == L"numeric") name = Name::Number;
  else if (keyboard == L"phone-pad") name = Name::TelephoneNumber;
  else if (keyboard == L"email-address") name = Name::EmailSmtpAddress;
  else if (keyboard == L"url") name = Name::Url;
  else if (keyboard == L"web-search") name = Name::Search;
  const auto current = field.InputScope();
  if (current && current.Names().Size() && current.Names().GetAt(0).NameValue() == name) return;
  if (name == Name::Default) {
    if (current) field.InputScope(nullptr);
    return;
  }
  xamlInput::InputScope scope;
  scope.Names().Append(xamlInput::InputScopeName(name));
  field.InputScope(scope);
}

void Controls::attach(const ContentIsland& island, const Canvas& layer, const ChildSiteLink& link, Emit emit) {
  island_ = island;
  layer_ = layer;
  // holds focus when no control does; WinUI would hand it to the nearest field
  layer_.IsTabStop(true);
  link_ = link;
  emit_ = std::move(emit);
  const auto navigation = islandInput::InputFocusNavigationHost::GetForSiteLink(link_);
  navigation.DepartFocusRequested([this](const auto&, const auto& args) {
    const bool moved = islandInput::InputFocusController::GetForIsland(island_).TrySetFocus();
    args.Result(moved ? islandInput::FocusNavigationResult::Moved : islandInput::FocusNavigationResult::NotMoved);
  });
}

Controls::Element Controls::create(peach_node node, Control& control) {
  const auto previewKey = [this, node](const Windows::Foundation::IInspectable& sender,
                                       const xamlInput::KeyRoutedEventArgs& args) {
    auto found = controls_.find(node);
    if (found == controls_.end() || found->second.updating) return;
    const auto status = args.KeyStatus();
    TranslatedKey translated;
    if (translateWin32Key(unsigned(args.Key()), status.ScanCode, status.IsExtendedKey, translated) &&
        !translated.key.empty()) {
      auto event = editorPayload(found->second.element, found->second.kind, found->second.eventCount);
      event.SetNamedValue(L"key", JsonValue::CreateStringValue(to_hstring(translated.key)));
      event.SetNamedValue(L"shiftKey", JsonValue::CreateBooleanValue((translated.modifiers & PEACH_KEY_SHIFT) != 0));
      event.SetNamedValue(L"ctrlKey", JsonValue::CreateBooleanValue((translated.modifiers & PEACH_KEY_CONTROL) != 0));
      event.SetNamedValue(L"altKey", JsonValue::CreateBooleanValue((translated.modifiers & PEACH_KEY_ALT) != 0));
      event.SetNamedValue(L"metaKey", JsonValue::CreateBooleanValue((translated.modifiers & PEACH_KEY_META) != 0));
      send(node, "keyPress", event);
      found = controls_.find(node);
      if (found == controls_.end()) return;
    }
    if (args.Key() != Windows::System::VirtualKey::Enter || found->second.composing) return;
    if (const auto text = sender.try_as<TextBox>(); text && text.AcceptsReturn()) return;
    const bool blur = found->second.submitBehavior == "blurAndSubmit";
    send(node, "submitEditing", editorPayload(found->second.element, found->second.kind, found->second.eventCount));
    args.Handled(true);
    if (blur) focus(node, false);
  };
  if (control.kind == L"text") {
    TextBox text;
    text.TextChanging([this, node](const TextBox& sender, const auto&) { textChanged(node, textOf(sender)); });
    text.TextCompositionStarted([this, node](const auto&, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end()) return;
      found->second.composing = true;
      if (core_) peach_dom_text_composition(core_, node, PEACH_DOM_COMPOSITION_START, nullptr, 0);
    });
    text.TextCompositionChanged([this, node](const TextBox& sender, const auto& args) {
      composition(node, PEACH_DOM_COMPOSITION_UPDATE, textOf(sender), args.StartIndex(), args.Length());
    });
    text.TextCompositionEnded([this, node](const TextBox& sender, const auto& args) {
      const auto found = controls_.find(node);
      if (found == controls_.end()) return;
      found->second.composing = false;
      const auto value = textOf(sender);
      const auto length = found->second.zeroLimit ? 0 : args.Length();
      textChanged(node, value);
      composition(node, PEACH_DOM_COMPOSITION_END, value, args.StartIndex(), length);
    });
    text.SelectionChanged([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      const auto text = sender.template as<TextBox>();
      JsonObject selection;
      auto event = editorPayload(text, found->second.kind, found->second.eventCount);
      selection.SetNamedValue(L"start", JsonValue::CreateNumberValue(text.SelectionStart()));
      selection.SetNamedValue(L"end", JsonValue::CreateNumberValue(text.SelectionStart() + text.SelectionLength()));
      event.SetNamedValue(L"selection", selection);
      send(node, "selectionChange", event);
    });
    text.PreviewKeyDown(previewKey);
    return text;
  }
  if (control.kind == L"password") {
    PasswordBox password;
    password.PasswordChanged([this, node](const auto& sender, const auto&) {
      textChanged(node, sender.template as<PasswordBox>().Password());
    });
    password.PreviewKeyDown(previewKey);
    return password;
  }
  if (control.kind == L"button") {
    Button button;
    button.Content(TextBlock());
    button.HorizontalAlignment(HorizontalAlignment::Stretch);
    button.Click([this, node](const auto&, const auto&) { send(node, "press", {}); });
    return button;
  }
  if (control.kind == L"checkbox") return CheckBox();
  if (control.kind == L"radio") return RadioButton();
  if (control.kind == L"select") {
    ComboBox select;
    select.MinWidth(0);
    select.MinHeight(0);
    // with winui's 38 for the arrow, the 44 a select's width leaves beside its longest option
    select.Padding({6, 0, 0, 0});
    select.VerticalContentAlignment(VerticalAlignment::Center);
    select.HorizontalAlignment(HorizontalAlignment::Stretch);
    select.VerticalAlignment(VerticalAlignment::Stretch);
    select.SelectionChanged([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      auto& control = found->second;
      const int index = sender.template as<ComboBox>().SelectedIndex();
      if (index < 0 || index >= int(control.options.size()) || index == control.selected) return;
      control.selected = index;
      JsonObject event;
      event.SetNamedValue(L"key", JsonValue::CreateStringValue(to_hstring(control.options[index].key)));
      event.SetNamedValue(L"eventCount", JsonValue::CreateNumberValue(++control.eventCount));
      send(node, "selectChange", event);
    });
    return select;
  }
  if (control.kind == L"toggle") {
    ToggleSwitch toggle;
    toggle.Toggled([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      JsonObject event;
      event.SetNamedValue(L"value", JsonValue::CreateBooleanValue(sender.template as<ToggleSwitch>().IsOn()));
      send(node, "toggle", event);
    });
    return toggle;
  }
  if (control.kind == L"switch") {
    ToggleSwitch toggle;
    toggle.OnContent(nullptr);
    toggle.OffContent(nullptr);
    toggle.MinWidth(0);
    toggle.Toggled([this, node](const auto& sender, const auto&) {
      const auto found = controls_.find(node);
      if (found == controls_.end() || found->second.updating) return;
      JsonObject event;
      event.SetNamedValue(L"value", JsonValue::CreateBooleanValue(sender.template as<ToggleSwitch>().IsOn()));
      send(node, "switchChange", event);
    });
    return toggle;
  }
  if (control.kind == L"spinner") {
    ProgressRing ring;
    ring.IsTabStop(false);
    return ring;
  }
  if (control.kind == L"scroll") {
    ScrollViewer scroll;
    scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    scroll.Content(TextBlock());
    scroll.ViewChanged([this, node](const auto& sender, const auto&) {
      const auto scroll = sender.template as<ScrollViewer>();
      JsonObject event;
      event.SetNamedValue(L"offset", JsonValue::CreateNumberValue(scroll.VerticalOffset()));
      send(node, "scroll", event);
    });
    return scroll;
  }
  if (control.kind == L"menu") {
    DropDownButton menu;
    menu.Content(TextBlock());
    menu.HorizontalAlignment(HorizontalAlignment::Stretch);
    return menu;
  }
  if (control.kind == L"webView") return WebView2();
  throw std::invalid_argument("unknown WinUI control");
}

namespace {
using CoreWebView = winrt::Microsoft::Web::WebView2::Core::CoreWebView2;

constexpr wchar_t webViewBridge[] =
    L"window.oneWebView = { postMessage: data => window.chrome.webview.postMessage(String(data)) };";

Windows::Data::Json::JsonObject navigation(const CoreWebView& web) {
  Windows::Data::Json::JsonObject state;
  state.SetNamedValue(L"url", Windows::Data::Json::JsonValue::CreateStringValue(web.Source()));
  state.SetNamedValue(L"title", Windows::Data::Json::JsonValue::CreateStringValue(web.DocumentTitle()));
  state.SetNamedValue(L"canGoBack", Windows::Data::Json::JsonValue::CreateBooleanValue(web.CanGoBack()));
  state.SetNamedValue(L"canGoForward", Windows::Data::Json::JsonValue::CreateBooleanValue(web.CanGoForward()));
  return state;
}
}  // namespace

fire_and_forget Controls::startWebView(peach_node node, WebView2 view, std::weak_ptr<WebPage> pending) {
  auto emit = [this, node, pending](std::string_view name, const JsonObject& event) {
    if (!pending.expired()) send(node, name, event);
  };
  try {
    view.DefaultBackgroundColor(Windows::UI::Color{0, 0, 0, 0});
    co_await view.EnsureCoreWebView2Async();
    if (pending.expired()) co_return;
    const auto web = view.CoreWebView2();
    if (pending.lock()->spec.GetNamedBoolean(L"frame", false)) {
      web.NavigationCompleted([emit](const auto&, const auto& args) {
        if (args.IsSuccess()) emit("iframeLoad", {});
      });
    } else {
      web.WebMessageReceived([emit](const auto&, const auto& message) {
        JsonObject event;
        event.SetNamedValue(L"data", JsonValue::CreateStringValue(message.TryGetWebMessageAsString()));
        emit("onMessage", event);
      });
      web.NavigationStarting([emit](const CoreWebView& web, const auto&) {
        emit("onLoadingStart", navigation(web));
      });
      web.NavigationCompleted([emit](const CoreWebView& web, const auto& args) {
        if (!args.IsSuccess()) {
          JsonObject event;
          event.SetNamedValue(L"description", JsonValue::CreateStringValue(
              L"navigation failed with WebView2 status " + to_hstring(int32_t(args.WebErrorStatus()))));
          emit("onLoadingError", event);
          return;
        }
        if (const auto status = args.HttpStatusCode(); status >= 400) {
          JsonObject event;
          event.SetNamedValue(L"statusCode", JsonValue::CreateNumberValue(status));
          emit("onHttpError", event);
        }
        emit("onLoadingFinish", navigation(web));
      });
      web.ProcessFailed([emit](const auto&, const auto&) {
        emit("onContentProcessDidTerminate", {});
      });
      web.DOMContentLoaded([pending](const CoreWebView& web, const auto&) {
        if (const auto page = pending.lock()) {
          const auto script = page->spec.GetNamedString(L"injectedJavaScript", L"");
          if (!script.empty()) web.ExecuteScriptAsync(L"(() => {\n" + script + L"\n})()");
        }
      });
      // WebView2 only guarantees the bridge on navigations started after registration.
      co_await web.AddScriptToExecuteOnDocumentCreatedAsync(webViewBridge);
    }
    if (const auto page = pending.lock()) {
      page->ready = true;
      showWebView(view, *page);
    }
  } catch (const hresult_error& error) {
    JsonObject event;
    event.SetNamedValue(L"description", JsonValue::CreateStringValue(error.message()));
    emit("onLoadingError", event);
  }
}

namespace {
std::wstring escapeHtmlAttr(std::wstring_view text) {
  std::wstring out;
  out.reserve(text.size());
  for (wchar_t ch : text) {
    switch (ch) {
      case L'&': out += L"&amp;"; break;
      case L'"': out += L"&quot;"; break;
      case L'<': out += L"&lt;"; break;
      case L'>': out += L"&gt;"; break;
      default: out.push_back(ch); break;
    }
  }
  return out;
}

bool startsWithAsciiIcase(std::wstring_view text, size_t offset, std::wstring_view prefix) {
  if (offset + prefix.size() > text.size()) return false;
  for (size_t i = 0; i < prefix.size(); ++i) {
    wchar_t a = text[offset + i];
    if (a >= L'A' && a <= L'Z') a = static_cast<wchar_t>(a - L'A' + L'a');
    if (a != prefix[i]) return false;
  }
  return true;
}

bool isHtmlSpace(wchar_t ch) {
  return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == L'\f';
}

size_t findTagEnd(std::wstring_view html, size_t pos) {
  wchar_t quote = 0;
  for (size_t i = pos; i < html.size(); ++i) {
    const wchar_t ch = html[i];
    if (quote) {
      if (ch == quote) quote = 0;
      continue;
    }
    if (ch == L'"' || ch == L'\'') quote = ch;
    else if (ch == L'>') return i;
  }
  return std::wstring_view::npos;
}

void skipSpaceAndComments(std::wstring_view html, size_t& pos) {
  while (pos < html.size()) {
    while (pos < html.size() && isHtmlSpace(html[pos])) ++pos;
    if (!startsWithAsciiIcase(html, pos, L"<!--")) break;
    const auto end = html.find(L"-->", pos + 4);
    if (end == std::wstring_view::npos) {
      pos = html.size();
      break;
    }
    pos = end + 3;
  }
}

bool matchesTagName(std::wstring_view html, size_t pos, std::wstring_view name) {
  if (!startsWithAsciiIcase(html, pos, name)) return false;
  const size_t after = pos + name.size();
  return after < html.size() && (html[after] == L'>' || html[after] == L'/' || isHtmlSpace(html[after]));
}

// insert <base> inside a real prolog <head>, or right after <html> / <!DOCTYPE> before content
std::wstring injectBaseHref(std::wstring_view html, std::wstring_view base) {
  const std::wstring tag = L"<base href=\"" + escapeHtmlAttr(base) + L"\">";
  size_t pos = (!html.empty() && html[0] == 0xFEFF) ? 1 : 0;
  size_t insertAt = pos;
  skipSpaceAndComments(html, pos);
  if (startsWithAsciiIcase(html, pos, L"<!doctype")) {
    const auto close = findTagEnd(html, pos + 9);
    if (close != std::wstring_view::npos) {
      pos = close + 1;
      insertAt = pos;
      skipSpaceAndComments(html, pos);
    }
  }
  if (matchesTagName(html, pos, L"<html")) {
    const auto close = findTagEnd(html, pos + 5);
    if (close != std::wstring_view::npos) {
      pos = close + 1;
      insertAt = pos;
      skipSpaceAndComments(html, pos);
    }
  }
  if (matchesTagName(html, pos, L"<head")) {
    const auto close = findTagEnd(html, pos + 5);
    if (close != std::wstring_view::npos) insertAt = close + 1;
  }
  return std::wstring(html.substr(0, insertAt)) + tag + std::wstring(html.substr(insertAt));
}
}

void Controls::showWebView(const WebView2& view, WebPage& page) {
  const auto web = view.CoreWebView2();
  const auto source = page.spec.GetNamedObject(L"source", JsonObject());
  const auto uri = source.GetNamedString(L"uri", L"");
  const auto html = source.GetNamedString(L"html", L"");
  const auto base = source.GetNamedString(L"baseUrl", L"");
  // NavigateToString takes no base, so a document's relative links resolve through <base>
  const auto shown = uri.empty()
      ? (base.empty() ? html : hstring(injectBaseHref(std::wstring_view(html), std::wstring_view(base))))
      : uri;
  if (shown == page.shown) return;
  page.shown = shown;
  if (uri.empty()) web.NavigateToString(shown);
  else web.Navigate(uri);
}

void Controls::theme(ElementTheme theme) {
  // a child island does not inherit the render panel's requested theme.
  theme_ = theme;
  for (auto& [_, control] : controls_) control.slot.RequestedTheme(theme);
}

std::pair<Controls::Control&, bool> Controls::mount(peach_node node, const hstring& kind) {
  if (const auto found = controls_.find(node); found != controls_.end() && found->second.kind != kind)
    remove(node);
  auto [it, created] = controls_.try_emplace(node);
  auto& control = it->second;
  if (created) {
    control.kind = kind;
    control.element = create(node, control);
    control.slot = Grid();
    control.slot.RequestedTheme(theme_);
    control.slot.Children().Append(control.element);
    if (kind == L"button" || kind == L"menu") {
      control.element.Loaded([this, node](const auto&, const auto&) {
        if (!controls_.contains(node)) return;
        const auto size = measure(node);
        JsonObject event;
        event.SetNamedValue(L"width", JsonValue::CreateNumberValue(size.Width));
        event.SetNamedValue(L"height", JsonValue::CreateNumberValue(size.Height));
        send(node, "size", event);
      });
    }
    // off the page until its first layout. an island per control would take clicks only some frames after it shows.
    Canvas::SetLeft(control.slot, -10000);
    layer_.Children().Append(control.slot);
    if (kind == L"checkbox" || kind == L"radio" || kind == L"spinner") {
      // passive controls pass taps to the pointer grid.
      control.slot.IsHitTestVisible(false);
      return {control, created};
    }
    control.element.GotFocus([this, node](const auto&, const auto&) {
      const auto found = controls_.find(node);
      JsonObject payload;
      if (found != controls_.end()) {
        found->second.focused = true;
        if (found->second.kind == L"text" || found->second.kind == L"password")
          payload = editorPayload(found->second.element, found->second.kind, found->second.eventCount);
      }
      if (core_) peach_focus_set(core_, surface_, node, PEACH_FOCUS_ORIGIN_NATIVE, nullptr);
      send(node, "focus", payload);
    });
    control.element.LostFocus([this, node](const auto&, const auto&) {
      const auto found = controls_.find(node);
      const bool isEditor = found != controls_.end() &&
          (found->second.kind == L"text" || found->second.kind == L"password");
      const bool updating = found != controls_.end() && found->second.updating;
      JsonObject payload;
      if (found != controls_.end()) {
        found->second.focused = false;
        if (isEditor)
          payload = editorPayload(found->second.element, found->second.kind, found->second.eventCount);
      }
      if (core_ && peach_focus_current(core_, surface_, nullptr) == node)
        peach_focus_set(core_, surface_, PEACH_NODE_NONE, PEACH_FOCUS_ORIGIN_NATIVE, nullptr);
      send(node, "blur", payload);
      if (isEditor && !updating) {
        if (const auto after = controls_.find(node); after != controls_.end() && !after->second.updating)
          send(node, "endEditing", editorPayload(after->second.element, after->second.kind, after->second.eventCount));
      }
    });
  }
  return {control, created};
}

void Controls::checkable(peach_node node, const peach_container::DomCheckable& field) {
  if (!field.mounted) return remove(node);
  auto [control, created] = mount(node, field.radio ? L"radio" : L"checkbox");
  const auto button = control.element.as<Primitives::ToggleButton>();
  if (created) {
    button.IsTabStop(false);
    button.MinWidth(0);
    button.MinHeight(0);
    Automation::AutomationProperties::SetAccessibilityView(button, Automation::Peers::AccessibilityView::Raw);
  }
  const auto tint = field.tint.type == peach_container::Color::Type::argb
      ? std::optional(field.tint.argb) : std::nullopt;
  if (control.tint != tint) {
    control.tint = tint;
    const auto color = tint ? std::optional(peach::desktop::FieldColor::fromArgb(*tint)) : std::nullopt;
    const auto resources = button.Resources();
    if (field.radio) {
      applyResourceBrush(resources, {
        L"RadioButtonOuterEllipseCheckedFill",
        L"RadioButtonOuterEllipseCheckedFillPointerOver",
        L"RadioButtonOuterEllipseCheckedFillPressed",
        L"RadioButtonOuterEllipseCheckedStroke",
        L"RadioButtonOuterEllipseCheckedStrokePointerOver",
        L"RadioButtonOuterEllipseCheckedStrokePressed",
      }, color);
    } else {
      applyResourceBrush(resources, {
        L"CheckBoxCheckBackgroundFillChecked",
        L"CheckBoxCheckBackgroundFillCheckedPointerOver",
        L"CheckBoxCheckBackgroundFillCheckedPressed",
        L"CheckBoxCheckBackgroundStrokeChecked",
        L"CheckBoxCheckBackgroundStrokeCheckedPointerOver",
        L"CheckBoxCheckBackgroundStrokeCheckedPressed",
      }, color);
    }
    refreshThemeResources(button);
  }
  button.IsEnabled(!field.disabled);
  button.IsChecked(box_value(field.checked).as<winrt::Windows::Foundation::IReference<bool>>());
}

void Controls::select(peach_node node, const peach_container::DomSelect& field) {
  if (!field.mounted) return remove(node);
  auto& control = mount(node, L"select").first;
  const auto select = control.element.as<ComboBox>();
  control.updating = true;
  control.eventCount = uint32_t(field.acknowledged);
  control.selected = -1;
  std::vector<Option> options;
  for (const auto& option : field.options) {
    if (option.key == field.selection) control.selected = int(options.size());
    options.push_back({std::string(option.key), std::string(option.label), option.disabled});
  }
  if (control.options != options) {
    control.options = std::move(options);
    select.Items().Clear();
    for (const auto& option : control.options) {
      ComboBoxItem item;
      item.Content(box_value(to_hstring(option.label)));
      item.IsEnabled(!option.disabled);
      select.Items().Append(item);
    }
  }
  select.SelectedIndex(control.selected);
  select.IsEnabled(!field.disabled);
  Automation::AutomationProperties::SetName(select, to_hstring(std::string(field.label)));
  control.updating = false;
}

void Controls::configure(peach_node node, const hstring& kind, const JsonObject& props) {
  auto [control, created] = mount(node, kind);
  struct Updating {
    bool& flag;
    ~Updating() { flag = false; }
  } updating{control.updating};
  control.updating = true;
  const auto label = jsonString(props, L"label").value_or(jsonString(props, L"accessibilityLabel").value_or(L""));
  Automation::AutomationProperties::SetName(control.element, label);
  const auto enabled = !jsonBool(props, L"disabled", false);
  auto configureEditor = [&](const auto& editor, hstring current, auto setValue, bool multiline) {
    const auto revision = props.GetNamedNumber(L"domRevision", 0);
    if (std::exchange(control.domRevision, revision) != revision) control.eventCount = 0;
    control.authoredStyle = parseAuthoredStyle(props);
    control.styleGeneration.reset();
    const auto behavior = jsonString(props, L"submitBehavior").value_or(L"");
    control.submitBehavior = behavior.empty()
        ? (multiline ? "newline" : "blurAndSubmit")
        : to_string(behavior);
    const auto limit = static_cast<int>(jsonNumber(props, L"maxLength").value_or(-1));
    editor.MaxLength(std::max(0, limit));
    editor.PlaceholderText(jsonString(props, L"placeholder").value_or(L""));
    configureKeyboard(editor, props, kind == L"password");
    if (!control.composing && jsonNumber(props, L"mostRecentEventCount").value_or(0) >= control.eventCount) {
      const auto value = jsonString(props, L"text").value_or(L"");
      if (current != value) setValue(value);
      current = value;
    }
    // winui zero means unlimited. dom zero still allows deletion and controlled values.
    if (limit != 0) control.zeroLimit.reset();
    else if (!control.composing || !control.zeroLimit) control.zeroLimit = std::move(current);
  };
  if (kind == L"text") {
    const auto text = control.element.as<TextBox>();
    const bool multiline = props.GetNamedBoolean(L"multiline", false);
    text.IsEnabled(enabled);
    text.IsReadOnly(!props.GetNamedBoolean(L"editable", true));
    text.IsSpellCheckEnabled(props.GetNamedBoolean(L"spellCheck", props.GetNamedBoolean(L"autoCorrect", true)));
    configureEditor(text, textOf(text), [&](const hstring& value) { text.Text(value); }, multiline);
    text.AcceptsReturn(multiline && control.submitBehavior == "newline");
    text.TextWrapping(multiline ? TextWrapping::Wrap : TextWrapping::NoWrap);
  } else if (kind == L"password") {
    const auto password = control.element.as<PasswordBox>();
    password.IsEnabled(enabled && props.GetNamedBoolean(L"editable", true));
    configureEditor(password, password.Password(), [&](const hstring& value) { password.Password(value); }, false);
  } else if (kind == L"button") {
    const auto button = control.element.as<Button>();
    button.Content().as<TextBlock>().Text(label);
    button.IsEnabled(enabled);
  } else if (kind == L"toggle") {
    const auto toggle = control.element.as<ToggleSwitch>();
    toggle.Header(box_value(label));
    toggle.IsOn(jsonBool(props, L"value", false));
    toggle.IsEnabled(enabled);
  } else if (kind == L"switch") {
    const auto toggle = control.element.as<ToggleSwitch>();
    toggle.IsOn(jsonBool(props, L"value", false));
    toggle.IsEnabled(enabled);
    Automation::AutomationProperties::SetHelpText(toggle, jsonString(props, L"hint").value_or(L""));
    const auto nextOn = jsonArgb(props, L"onTint");
    const auto nextOff = jsonArgb(props, L"offTint");
    const auto nextThumb = jsonArgb(props, L"thumbTint");
    const auto resources = toggle.Resources();
    bool resourcesChanged = false;
    if (control.onTint != nextOn) {
      control.onTint = nextOn;
      resourcesChanged |= applyResourceBrush(resources, {
        L"ToggleSwitchFillOn",
        L"ToggleSwitchFillOnPointerOver",
        L"ToggleSwitchFillOnPressed",
      }, nextOn);
    }
    if (control.offTint != nextOff) {
      control.offTint = nextOff;
      resourcesChanged |= applyResourceBrush(resources, {
        L"ToggleSwitchFillOff",
        L"ToggleSwitchFillOffPointerOver",
        L"ToggleSwitchFillOffPressed",
      }, nextOff);
    }
    if (control.thumbTint != nextThumb) {
      control.thumbTint = nextThumb;
      resourcesChanged |= applyResourceBrush(resources, {
        L"ToggleSwitchKnobFillOn",
        L"ToggleSwitchKnobFillOnPointerOver",
        L"ToggleSwitchKnobFillOnPressed",
        L"ToggleSwitchKnobFillOff",
        L"ToggleSwitchKnobFillOffPointerOver",
        L"ToggleSwitchKnobFillOffPressed",
      }, nextThumb);
    }
    if (resourcesChanged) refreshThemeResources(toggle);
  } else if (kind == L"spinner") {
    const auto ring = control.element.as<ProgressRing>();
    const bool animating = jsonBool(props, L"animating", true);
    const bool hidesWhenStopped = jsonBool(props, L"hidesWhenStopped", true);
    const bool large = jsonString(props, L"size").value_or(L"small") == L"large";
    control.intrinsic = large ? 32 : 16;
    ring.Width(control.intrinsic);
    ring.Height(control.intrinsic);
    ring.IsActive(animating);
    ring.Visibility(animating || !hidesWhenStopped ? Visibility::Visible : Visibility::Collapsed);
    const auto nextColor = jsonArgb(props, L"color");
    if (control.fgColor != nextColor) {
      control.fgColor = nextColor;
      if (nextColor) ring.Foreground(solidBrush(*nextColor));
      else ring.ClearValue(Microsoft::UI::Xaml::Controls::Control::ForegroundProperty());
    }
  } else if (kind == L"scroll") {
    const auto scroll = control.element.as<ScrollViewer>();
    scroll.Content().as<TextBlock>().Text(props.GetNamedString(L"text", L""));
  } else if (kind == L"webView") {
    if (created) control.web = std::make_shared<WebPage>();
    control.web->spec = props;
    const auto view = control.element.as<WebView2>();
    if (created) startWebView(node, view, control.web);
    else if (control.web->ready) showWebView(view, *control.web);
  } else if (kind == L"menu") {
    const auto menu = control.element.as<DropDownButton>();
    menu.Content().as<TextBlock>().Text(label);
    menu.IsEnabled(enabled);
    MenuFlyout flyout;
    flyout.ShouldConstrainToRootBounds(true);
    const auto items = props.GetNamedArray(L"items", Windows::Data::Json::JsonArray());
    for (uint32_t index = 0; index < items.Size(); ++index) {
      MenuFlyoutItem item;
      item.Text(items.GetStringAt(index));
      item.Click([this, node, index](const auto&, const auto&) {
        JsonObject event;
        event.SetNamedValue(L"index", JsonValue::CreateNumberValue(index));
        send(node, "select", event);
      });
      flyout.Items().Append(item);
    }
    menu.Flyout(flyout);
  }
  if (created && props.GetNamedBoolean(L"autoFocus", false)) focus(node, true);
}

void Controls::textChanged(peach_node node, hstring value) {
  const auto found = controls_.find(node);
  if (found == controls_.end() || found->second.updating || found->second.composing) return;
  auto& control = found->second;
  if (control.zeroLimit) {
    const std::wstring_view previous = *control.zeroLimit;
    const auto [start, beforeEnd, afterEnd] = peach::utf16Edit(previous, std::wstring_view(value));
    if (afterEnd > start) {
      value = hstring(previous.substr(0, start)) + hstring(previous.substr(beforeEnd));
      control.updating = true;
      if (control.kind == L"password") control.element.as<PasswordBox>().Password(value);
      else {
        const auto text = control.element.as<TextBox>();
        text.Text(value);
        text.Select(start, 0);
      }
      control.updating = false;
    }
    if (value == *control.zeroLimit) return;
    control.zeroLimit = value;
  }
  JsonObject event;
  event.SetNamedValue(L"text", JsonValue::CreateStringValue(value));
  event.SetNamedValue(L"eventCount", JsonValue::CreateNumberValue(++control.eventCount));
  send(node, "change", event);
}

void Controls::composition(peach_node node, peach_dom_edit_kind phase, const hstring& text, int start, int length) {
  if (!core_) return;
  const auto size = int(text.size());
  start = std::clamp(start, 0, size);
  length = std::clamp(length, 0, size - start);
  const std::vector<uint16_t> data(text.begin() + start, text.begin() + start + length);
  peach_dom_text_composition(core_, node, phase, data.data(), data.size());
}

Windows::Foundation::Size Controls::measure(peach_node node) {
  const auto& control = controls_.at(node);
  control.element.as<Microsoft::UI::Xaml::Controls::Control>().ApplyTemplate();
  const float infinity = std::numeric_limits<float>::infinity();
  control.element.Measure({infinity, infinity});
  const auto size = control.element.DesiredSize();
  control.element.InvalidateMeasure();
  return size;
}

Windows::Foundation::Size Controls::switchSize() {
  if (!switchSize_) {
    ToggleSwitch probe;
    probe.OnContent(nullptr);
    probe.OffContent(nullptr);
    probe.MinWidth(0);
    probe.ApplyTemplate();
    const float infinity = std::numeric_limits<float>::infinity();
    probe.Measure({infinity, infinity});
    auto size = probe.DesiredSize();
    if (size.Width <= 0 || size.Height <= 0) size = {40, 20};
    switchSize_ = size;
  }
  return *switchSize_;
}

bool Controls::commandRole(std::string_view role, bool perform) {
  for (auto& [_, control] : controls_) {
    if (!control.focused) continue;
    if (const auto text = control.element.try_as<TextBox>()) {
      const bool editable = text.IsEnabled() && !text.IsReadOnly();
      const bool hasSelection = text.SelectionLength() > 0;
      if (role == "copy") {
        if (!hasSelection) return false;
        if (perform) text.CopySelectionToClipboard();
        return true;
      }
      if (role == "cut") {
        if (!editable || !hasSelection) return false;
        if (perform) text.CutSelectionToClipboard();
        return true;
      }
      if (role == "paste" || role == "pasteAndMatchStyle") {
        if (!editable) return false;
        if (perform) text.PasteFromClipboard();
        return true;
      }
      if (role == "delete") {
        if (!editable || !hasSelection) return false;
        if (perform) text.SelectedText(L"");
        return true;
      }
      if (role == "selectAll") {
        if (perform) text.SelectAll();
        return true;
      }
      if (role == "undo") {
        if (!editable || !text.CanUndo()) return false;
        if (perform) text.Undo();
        return true;
      }
      if (role == "redo") {
        if (!editable || !text.CanRedo()) return false;
        if (perform) text.Redo();
        return true;
      }
      return false;
    }
    if (const auto password = control.element.try_as<PasswordBox>()) {
      if (role == "paste" || role == "pasteAndMatchStyle") {
        if (!password.IsEnabled()) return false;
        if (perform) password.PasteFromClipboard();
        return true;
      }
      if (role == "selectAll") {
        if (perform) password.SelectAll();
        return true;
      }
      return false;
    }
  }
  return false;
}

void Controls::remove(peach_node node) {
  const auto found = controls_.find(node);
  if (found == controls_.end()) return;
  auto control = std::move(found->second);
  controls_.erase(found);
  if (control.web) {
    control.web.reset();
    control.element.as<WebView2>().Close();
  }
  if (control.element.FocusState() != FocusState::Unfocused) layer_.Focus(FocusState::Programmatic);
  uint32_t index = 0;
  const auto children = layer_.Children();
  if (children.IndexOf(control.slot, index)) children.RemoveAt(index);
}

winrt::com_ptr<IRawElementProviderFragmentRoot> Controls::automationProvider(peach_node node) const {
  const auto found = controls_.find(node);
  if (found == controls_.end() || !found->second.visible() || !found->second.interactive()) return nullptr;
  return link_.AutomationProvider().try_as<IRawElementProviderFragmentRoot>();
}

std::vector<winrt::com_ptr<IRawElementProviderFragmentRoot>> Controls::automationProviders() const {
  for (const auto& [_, control] : controls_)
    if (control.visible() && control.interactive())
      if (auto provider = link_.AutomationProvider().try_as<IRawElementProviderFragmentRoot>()) return {std::move(provider)};
  return {};
}

void Controls::updateFieldStyle(peach_core* core, peach_node node, Control& control, uint64_t generation) {
  if (control.styleGeneration == generation) return;
  control.styleGeneration = generation;
  const auto style = peach::desktop::resolveFieldStyle(core, node, control.authoredStyle);
  if (control.appliedStyle == style) return;
  const auto previous = std::move(control.appliedStyle);
  control.appliedStyle = style;
  const auto ctrl = control.element.as<Microsoft::UI::Xaml::Controls::Control>();
  const auto textBox = control.element.try_as<TextBox>();
  const auto passwordBox = control.element.try_as<PasswordBox>();
  if (!previous || previous->family != style.family) {
    std::string joined;
    for (const auto& family : peach::css::fontFamilyNames(style.family)) {
      if (!joined.empty()) joined += ", ";
      joined += peach::desktop::windowsFonts.resolve(family);
    }
    if (!joined.empty()) ctrl.FontFamily(Media::FontFamily(to_hstring(joined)));
    else ctrl.ClearValue(Microsoft::UI::Xaml::Controls::Control::FontFamilyProperty());
  }
  if (!previous || previous->size != style.size) {
    if (style.size && std::isfinite(*style.size) && *style.size > 0) ctrl.FontSize(*style.size);
    else ctrl.ClearValue(Microsoft::UI::Xaml::Controls::Control::FontSizeProperty());
  }
  if (!previous || previous->weight != style.weight) {
    if (style.weight > 0 && style.weight <= 1000)
      ctrl.FontWeight(Windows::UI::Text::FontWeight{static_cast<uint16_t>(std::min(style.weight, 999))});
    else ctrl.ClearValue(Microsoft::UI::Xaml::Controls::Control::FontWeightProperty());
  }
  if (!previous || previous->italic != style.italic) {
    if (style.italic) ctrl.FontStyle(Windows::UI::Text::FontStyle::Italic);
    else ctrl.ClearValue(Microsoft::UI::Xaml::Controls::Control::FontStyleProperty());
  }
  if (!previous || previous->letterSpacing != style.letterSpacing || previous->size != style.size) {
    if (style.letterSpacing && ctrl.FontSize() > 0)
      ctrl.CharacterSpacing(static_cast<int32_t>(std::lround(style.letterSpacing * 1000 / ctrl.FontSize())));
    else ctrl.ClearValue(Microsoft::UI::Xaml::Controls::Control::CharacterSpacingProperty());
  }
  const auto resources = ctrl.Resources();
  bool resourcesChanged = false;
  if (!previous || previous->color != style.color) {
    if (style.color) ctrl.Foreground(solidBrush(*style.color));
    else ctrl.ClearValue(Microsoft::UI::Xaml::Controls::Control::ForegroundProperty());
    resourcesChanged |= applyResourceBrush(resources, {
      L"TextControlForegroundPointerOver",
      L"TextControlForegroundFocused",
      L"ComboBoxForegroundFocused",
      L"ComboBoxForegroundFocusedPressed",
    }, style.color);
  }
  if (!previous || previous->placeholder != style.placeholder) {
    if (textBox) {
      if (style.placeholder) textBox.PlaceholderForeground(solidBrush(*style.placeholder));
      else textBox.ClearValue(TextBox::PlaceholderForegroundProperty());
    }
    resourcesChanged |= applyResourceBrush(resources, {
      L"TextControlPlaceholderForeground",
      L"TextControlPlaceholderForegroundPointerOver",
      L"TextControlPlaceholderForegroundFocused",
    }, style.placeholder);
  }
  if (!previous || previous->caret != style.caret) {
    resourcesChanged |= applyResourceBrush(resources, {L"TextControlCaretBrush"}, style.caret);
  }
  if (!previous || previous->selection != style.selection) {
    if (textBox) {
      if (style.selection) textBox.SelectionHighlightColor(solidBrush(*style.selection));
      else textBox.ClearValue(TextBox::SelectionHighlightColorProperty());
    } else if (passwordBox) {
      if (style.selection) passwordBox.SelectionHighlightColor(solidBrush(*style.selection));
      else passwordBox.ClearValue(PasswordBox::SelectionHighlightColorProperty());
    }
  }
  if (textBox && (!previous || previous->align != style.align)) {
    if (style.align.empty()) {
      textBox.ClearValue(TextBox::TextAlignmentProperty());
    } else {
      const bool rtl = textBox.FlowDirection() == FlowDirection::RightToLeft;
      const auto align = style.align == "center" ? TextAlignment::Center
          : style.align == "justify" ? TextAlignment::Justify
          : style.align == "left" ? TextAlignment::Left
          : style.align == "right" ? TextAlignment::Right
          : style.align == "end" ? (rtl ? TextAlignment::Left : TextAlignment::Right)
          : (rtl ? TextAlignment::Right : TextAlignment::Left);
      textBox.TextAlignment(align);
    }
  }
  if (resourcesChanged) refreshThemeResources(ctrl);
}

void Controls::layout(peach_core* core, peach_surface surface) {
  core_ = core;
  surface_ = surface;
  const auto generation = peach_css_generation(core);
  std::vector<peach_node> removed;
  for (auto& [node, control] : controls_) {
    const auto next = measureControl(core, surface, node);
    if (!next) {
      removed.push_back(node);
      continue;
    }
    if (control.kind == L"select" && control.styleGeneration != generation)
      control.element.FlowDirection(peach::desktop::computedCssValue(core, node, "direction") == "rtl"
          ? FlowDirection::RightToLeft : FlowDirection::LeftToRight);
    if (control.kind == L"text" || control.kind == L"password" || control.kind == L"select")
      updateFieldStyle(core, node, control, generation);
    if (control.geometry == next) continue;
    control.geometry = next;
    control.slot.Visibility(control.visible() ? Visibility::Visible : Visibility::Collapsed);
    if (!control.visible()) continue;
    const auto& frame = next->frame;
    const auto& clip = next->clip;
    control.slot.Opacity(next->opacity);
    if (clip.width < frame.width || clip.height < frame.height) {
      auto bounds = control.slot.Clip();
      if (!bounds) {
        bounds = Microsoft::UI::Xaml::Media::RectangleGeometry();
        control.slot.Clip(bounds);
      }
      bounds.Rect({float(clip.x - frame.x), float(clip.y - frame.y), float(clip.width), float(clip.height)});
    } else {
      control.slot.Clip(nullptr);
    }
    Canvas::SetLeft(control.slot, frame.x);
    Canvas::SetTop(control.slot, frame.y);
    control.slot.Width(frame.width);
    control.slot.Height(frame.height);
  }
  for (auto node : removed) remove(node);
}

void Controls::testInput(peach_node node, const std::optional<std::string>& value) {
  const auto& control = controls_.at(node);
  if (!control.visible() || !control.interactive()) throw std::runtime_error("the control is not visible");
  const auto peer = Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(control.element);
  if (!peer || !peer.IsEnabled()) throw std::runtime_error("the control is not enabled");
  if (control.kind == L"text" || control.kind == L"password") {
    if (value && control.kind == L"text" && control.element.as<TextBox>().IsReadOnly())
      throw std::runtime_error("the field is read-only");
    focus(node, true);
    if (!value) return;
    if (control.kind == L"text") control.element.as<TextBox>().Text(to_hstring(*value));
    else control.element.as<PasswordBox>().Password(to_hstring(*value));
    return;
  }
  if (value) throw std::runtime_error("the target is not an editable control");
  using Automation::Peers::PatternInterface;
  if (auto action = peer.GetPattern(PatternInterface::Invoke).try_as<Automation::Provider::IInvokeProvider>())
    action.Invoke();
  else if (auto toggle = peer.GetPattern(PatternInterface::Toggle).try_as<Automation::Provider::IToggleProvider>())
    toggle.Toggle();
  else if (auto selection = peer.GetPattern(PatternInterface::SelectionItem).try_as<Automation::Provider::ISelectionItemProvider>())
    selection.Select();
  else if (auto list = peer.GetPattern(PatternInterface::ExpandCollapse).try_as<Automation::Provider::IExpandCollapseProvider>())
    list.Expand();
  else throw std::runtime_error("the control does not support a tap");
}

void Controls::focus(peach_node node, bool focused) {
  const auto found = controls_.find(node);
  // the page answers each focus report with the state it reported; moving focus for it never settles
  if (found == controls_.end() || !found->second.interactive() ||
      found->second.focused == focused) return;
  found->second.focused = focused;
  if (focused) {
    const auto navigation = islandInput::InputFocusNavigationHost::GetForSiteLink(link_);
    found->second.focused = found->second.element.Focus(FocusState::Programmatic);
    navigation.NavigateFocus(islandInput::FocusNavigationRequest::Create(islandInput::FocusNavigationReason::Restore));
  } else if (const auto control = found->second.element.try_as<Microsoft::UI::Xaml::Controls::Control>()) {
    if (control.FocusState() != FocusState::Unfocused)
      islandInput::InputFocusController::GetForIsland(island_).TrySetFocus();
  }
}

void Controls::command(peach_node node, std::string_view command, const Windows::Data::Json::JsonArray& args) {
  if (command == "focus" || command == "blur") {
    focus(node, command == "focus");
    return;
  }
  const auto found = controls_.find(node);
  if (found != controls_.end() && found->second.kind == L"webView") {
    if (!found->second.web->ready) return;
    const auto web = found->second.element.as<WebView2>().CoreWebView2();
    if (command == "goBack") web.GoBack();
    else if (command == "goForward") web.GoForward();
    else if (command == "reload") web.Reload();
    else if (command == "injectJavaScript" && args.Size() == 1) web.ExecuteScriptAsync(args.GetStringAt(0));
    return;
  }
  if (command != "setTextAndSelection" || args.Size() != 4 || found == controls_.end()) return;
  auto& control = found->second;
  if (control.composing || args.GetNumberAt(0) < control.eventCount) return;
  const auto textArg = args.GetAt(1);
  const bool hasText = textArg.ValueType() == Windows::Data::Json::JsonValueType::String;
  const auto startArg = args.GetAt(2);
  const auto endArg = args.GetAt(3);
  if (const auto text = control.element.try_as<TextBox>()) {
    control.updating = true;
    if (hasText) {
      const auto value = textArg.GetString();
      if (textOf(text) != value) text.Text(value);
      if (control.zeroLimit) control.zeroLimit = value;
    }
    if (startArg.ValueType() == Windows::Data::Json::JsonValueType::Number &&
        endArg.ValueType() == Windows::Data::Json::JsonValueType::Number) {
      const int rawStart = int(startArg.GetNumber());
      const int rawEnd = int(endArg.GetNumber());
      if (rawStart >= 0 && rawEnd >= 0) {
        const auto size = int(text.Text().size());
        const auto start = std::clamp(rawStart, 0, size);
        const auto end = std::clamp(rawEnd, start, size);
        text.Select(start, end - start);
      }
    }
    control.updating = false;
  } else if (const auto password = control.element.try_as<PasswordBox>()) {
    if (!hasText) return;
    control.updating = true;
    const auto value = textArg.GetString();
    if (password.Password() != value) password.Password(value);
    if (control.zeroLimit) control.zeroLimit = value;
    control.updating = false;
  }
}

}  // namespace peach::windows_host
