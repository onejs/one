#include "Accessibility.h"
#include "Controls.h"

#include <winrt/Windows.Foundation.h>

#include "../native/DesktopAccessibility.h"
#include "../peach_core_focus.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach::windows_host {
using winrt::Windows::Foundation::IInspectable;
using winrt::Microsoft::UI::Content::ContentIsland;

namespace {

std::string_view semanticRole(const peach_accessibility_record& record) {
  return record.semantic_role.len
      ? std::string_view(record.semantic_role.utf8, record.semantic_role.len)
      : std::string_view{};
}

std::optional<CONTROLTYPEID> semanticControlType(std::string_view semantic) {
  if (semantic.empty()) return std::nullopt;
  static constexpr std::pair<std::string_view, CONTROLTYPEID> map[]{
      {"alert", UIA_GroupControlTypeId},
      {"alertdialog", UIA_PaneControlTypeId},
      {"button", UIA_ButtonControlTypeId},
      {"cell", UIA_DataItemControlTypeId},
      {"checkbox", UIA_CheckBoxControlTypeId},
      {"columnheader", UIA_HeaderItemControlTypeId},
      {"combobox", UIA_ComboBoxControlTypeId},
      {"dialog", UIA_PaneControlTypeId},
      {"grid", UIA_DataGridControlTypeId},
      {"gridcell", UIA_DataItemControlTypeId},
      {"group", UIA_GroupControlTypeId},
      {"heading", UIA_TextControlTypeId},
      {"image", UIA_ImageControlTypeId},
      {"img", UIA_ImageControlTypeId},
      {"link", UIA_HyperlinkControlTypeId},
      {"list", UIA_ListControlTypeId},
      {"listbox", UIA_ListControlTypeId},
      {"listitem", UIA_ListItemControlTypeId},
      {"menu", UIA_MenuControlTypeId},
      {"menubar", UIA_MenuBarControlTypeId},
      {"menuitem", UIA_MenuItemControlTypeId},
      {"menuitemcheckbox", UIA_MenuItemControlTypeId},
      {"menuitemradio", UIA_MenuItemControlTypeId},
      {"option", UIA_ListItemControlTypeId},
      {"progressbar", UIA_ProgressBarControlTypeId},
      {"radio", UIA_RadioButtonControlTypeId},
      {"radiogroup", UIA_GroupControlTypeId},
      {"row", UIA_DataItemControlTypeId},
      {"rowgroup", UIA_GroupControlTypeId},
      {"rowheader", UIA_HeaderItemControlTypeId},
      {"searchbox", UIA_EditControlTypeId},
      {"separator", UIA_SeparatorControlTypeId},
      {"slider", UIA_SliderControlTypeId},
      {"spinbutton", UIA_SpinnerControlTypeId},
      {"status", UIA_StatusBarControlTypeId},
      {"switch", UIA_CheckBoxControlTypeId},
      {"tab", UIA_TabItemControlTypeId},
      {"table", UIA_TableControlTypeId},
      {"tablist", UIA_TabControlTypeId},
      {"tabpanel", UIA_PaneControlTypeId},
      {"textbox", UIA_EditControlTypeId},
      {"toolbar", UIA_ToolBarControlTypeId},
      {"tooltip", UIA_ToolTipControlTypeId},
      {"tree", UIA_TreeControlTypeId},
      {"treegrid", UIA_DataGridControlTypeId},
      {"treeitem", UIA_TreeItemControlTypeId},
  };
  for (const auto& [name, type] : map)
    if (name == semantic) return type;
  return std::nullopt;
}

bool isRadio(const peach_accessibility_record& record) {
  const auto semantic = semanticRole(record);
  return record.role == PEACH_ACCESSIBILITY_ROLE_RADIO ||
      semantic == "radio" || semantic == "menuitemradio";
}

bool hasSelectionItem(const peach_accessibility_record& record) {
  const auto semantic = semanticRole(record);
  return isRadio(record) || record.selected_state || (record.flags & PEACH_ACCESSIBILITY_SELECTED) ||
      record.role == PEACH_ACCESSIBILITY_ROLE_TAB ||
      semantic == "tab" || semantic == "option" || semantic == "treeitem";
}

bool hasToggle(const peach_accessibility_record& record) {
  if (isRadio(record)) return false;
  const auto semantic = semanticRole(record);
  return record.pressed ||
      record.role == PEACH_ACCESSIBILITY_ROLE_CHECKBOX ||
      record.role == PEACH_ACCESSIBILITY_ROLE_SWITCH ||
      semantic == "checkbox" || semantic == "switch" || semantic == "menuitemcheckbox" ||
      (record.flags & (PEACH_ACCESSIBILITY_CHECKED | PEACH_ACCESSIBILITY_UNCHECKED | PEACH_ACCESSIBILITY_MIXED));
}

bool hasExpandCollapse(const peach_accessibility_record& record) {
  return (record.flags & (PEACH_ACCESSIBILITY_EXPANDED | PEACH_ACCESSIBILITY_COLLAPSED)) != 0;
}

bool isSelected(const peach_accessibility_record& record) {
  return isRadio(record)
      ? (record.flags & PEACH_ACCESSIBILITY_CHECKED) != 0
      : (record.flags & PEACH_ACCESSIBILITY_SELECTED) != 0;
}

bool isSelectionContainer(CONTROLTYPEID type) {
  return type == UIA_TabControlTypeId || type == UIA_ListControlTypeId ||
      type == UIA_ComboBoxControlTypeId || type == UIA_GroupControlTypeId ||
      type == UIA_TreeControlTypeId || type == UIA_DataGridControlTypeId;
}

bool isInvalidRecord(const peach_accessibility_record& record) {
  return record.invalid_state == PEACH_ACCESSIBILITY_STATE_TRUE ||
      (!record.invalid_state && record.invalid);
}

std::string ariaProperties(const peach_accessibility_record& record) {
  std::string properties;
  const auto append = [&](std::string_view key, std::string_view value) {
    if (!properties.empty()) properties.push_back(';');
    properties.append(key);
    properties.push_back('=');
    properties.append(value);
  };
  const auto appendState = [&](std::string_view key, uint32_t token) {
    if (token == PEACH_ACCESSIBILITY_STATE_TRUE) append(key, "true");
    else if (token == PEACH_ACCESSIBILITY_STATE_FALSE) append(key, "false");
  };
  if (record.busy_state) appendState("busy", record.busy_state);
  else if (record.flags & PEACH_ACCESSIBILITY_BUSY) append("busy", "true");
  appendState("readonly", record.read_only_state);
  appendState("multiselectable", record.multiselectable_state);
  appendState("atomic", record.atomic_state);
  if (record.relevant) {
    std::string relevant;
    const auto addRelevant = [&](uint32_t bit, std::string_view name) {
      if (!(record.relevant & bit)) return;
      if (!relevant.empty()) relevant.push_back(' ');
      relevant.append(name);
    };
    addRelevant(PEACH_ACCESSIBILITY_RELEVANT_ADDITIONS, "additions");
    addRelevant(PEACH_ACCESSIBILITY_RELEVANT_REMOVALS, "removals");
    addRelevant(PEACH_ACCESSIBILITY_RELEVANT_TEXT, "text");
    if (!relevant.empty()) append("relevant", relevant);
  }
  switch (record.current) {
    case PEACH_ACCESSIBILITY_CURRENT_TRUE: append("current", "true"); break;
    case PEACH_ACCESSIBILITY_CURRENT_PAGE: append("current", "page"); break;
    case PEACH_ACCESSIBILITY_CURRENT_STEP: append("current", "step"); break;
    case PEACH_ACCESSIBILITY_CURRENT_LOCATION: append("current", "location"); break;
    case PEACH_ACCESSIBILITY_CURRENT_DATE: append("current", "date"); break;
    case PEACH_ACCESSIBILITY_CURRENT_TIME: append("current", "time"); break;
    case PEACH_ACCESSIBILITY_CURRENT_FALSE: append("current", "false"); break;
  }
  switch (record.has_popup) {
    case PEACH_ACCESSIBILITY_POPUP_MENU: append("haspopup", "menu"); break;
    case PEACH_ACCESSIBILITY_POPUP_LISTBOX: append("haspopup", "listbox"); break;
    case PEACH_ACCESSIBILITY_POPUP_TREE: append("haspopup", "tree"); break;
    case PEACH_ACCESSIBILITY_POPUP_GRID: append("haspopup", "grid"); break;
    case PEACH_ACCESSIBILITY_POPUP_DIALOG: append("haspopup", "dialog"); break;
    case PEACH_ACCESSIBILITY_POPUP_FALSE: append("haspopup", "false"); break;
  }
  if (record.row_count) append("rowcount", std::to_string(record.row_count));
  if (record.column_count) append("colcount", std::to_string(record.column_count));
  if (record.row_index) append("rowindex", std::to_string(record.row_index));
  if (record.column_index) append("colindex", std::to_string(record.column_index));
  return properties;
}

}  // namespace

struct AccessibilityTree {
  struct Node {
    peach_node parent = 0;
    CONTROLTYPEID type = UIA_GroupControlTypeId;
    std::vector<peach_node> children;
  };

  peach_core* core = nullptr;
  peach_surface surface = 0;
  HWND hwnd = nullptr;
  ContentIsland island{nullptr};
  const Controls* controls = nullptr;
  double scale = 1;
  bool dirty = true;
  std::unordered_map<peach_node, Node> nodes;
  std::unordered_map<peach_node, peach_node> owners;
  peach::desktop::AccessibilityRelations relations;

  void read() {
    if (!dirty || !core || !surface) return;
    dirty = false;
    nodes.clear();
    owners.clear();
    relations.clear();
    nodes.try_emplace(0);
    struct Placement { peach_node parent; bool hidden; peach_node wrapper = 0; };
    struct Visit {
      AccessibilityTree& tree;
      std::unordered_map<peach_node, Placement> placement;
    } visit{*this, {{0, {0, false}}}};
    peach_mount_read(core, surface, [](void* user, const peach_mount_node* mount) {
      auto& visit = *static_cast<Visit*>(user);
      auto& tree = visit.tree;
      peach_accessibility_record record{};
      peach_accessibility_read(tree.core, mount->node, &record);
      const auto parent = visit.placement.at(mount->parent);
      const bool hidden = parent.hidden || mount->opacity <= 0 ||
          (record.flags & PEACH_ACCESSIBILITY_HIDDEN) || tree.controls->contains(mount->node);
      auto& placement = visit.placement.emplace(mount->node, Placement{parent.parent, hidden}).first->second;
      if (hidden) return;
      tree.owners.emplace(mount->node, parent.parent);
      if (record.flags & PEACH_ACCESSIBILITY_EXCLUDED) return;
      CONTROLTYPEID type = UIA_GroupControlTypeId;
      static constexpr CONTROLTYPEID roles[]{
          UIA_TextControlTypeId, UIA_ButtonControlTypeId, UIA_HyperlinkControlTypeId,
          UIA_ImageControlTypeId, UIA_TextControlTypeId, UIA_TextControlTypeId,
          UIA_EditControlTypeId, UIA_SliderControlTypeId, UIA_CheckBoxControlTypeId,
          UIA_ButtonControlTypeId, UIA_TabItemControlTypeId, UIA_TextControlTypeId,
          UIA_CheckBoxControlTypeId, UIA_RadioButtonControlTypeId, UIA_ButtonControlTypeId,
          UIA_TabControlTypeId, UIA_ProgressBarControlTypeId};
      const auto semantic = semanticRole(record);
      if (const auto mapped = semanticControlType(semantic)) type = *mapped;
      else if (record.role && record.role < std::size(roles)) type = roles[record.role];
      else if (record.flags & PEACH_ACCESSIBILITY_ACTIVATE) type = UIA_ButtonControlTypeId;
      else if (mount->kind == PEACH_NODE_TEXT) type = UIA_TextControlTypeId;
      else if (!record.label.len &&
          !(record.flags & (PEACH_ACCESSIBILITY_ELEMENT | PEACH_ACCESSIBILITY_GROUP))) {
        placement.wrapper = tree.relations.flatten(parent.wrapper, mount->node, record);
        return;
      }
      if (type == UIA_TextControlTypeId && !peach_accessibility_label(tree.core, mount->node, nullptr, 0)) return;
      if (type == UIA_TextControlTypeId) tree.relations.text(parent.wrapper, mount->node);
      tree.nodes.emplace(mount->node, Node{parent.parent, type, {}});
      tree.nodes.at(parent.parent).children.push_back(mount->node);
      tree.owners[mount->node] = mount->node;
      placement.parent = mount->node;
    }, &visit);
  }
};

namespace {

winrt::com_ptr<IRawElementProviderFragment> fragment(const std::shared_ptr<AccessibilityTree>&, peach_node);
winrt::com_ptr<IRawElementProviderFragmentRoot> root(const std::shared_ptr<AccessibilityTree>&);

BSTR copyBstr(std::string_view utf8) {
  const auto wide = winrt::to_hstring(utf8);
  auto* text = SysAllocStringLen(wide.data(), wide.size());
  if (!text) throw std::bad_alloc();
  return text;
}

void setText(VARIANT* out, std::string_view utf8) {
  out->bstrVal = copyBstr(utf8);
  out->vt = VT_BSTR;
}

winrt::com_ptr<IRawElementProviderSimple> relationProvider(
    const std::shared_ptr<AccessibilityTree>& tree, peach_node target) {
  if (!target) return nullptr;
  if (tree->nodes.contains(target))
    return fragment(tree, target).as<IRawElementProviderSimple>();
  if (auto provider = tree->controls->automationProvider(target))
    return provider.try_as<IRawElementProviderSimple>();
  return nullptr;
}

template <class Provider>
HRESULT providerArray(const std::vector<winrt::com_ptr<Provider>>& providers, SAFEARRAY** out) {
  *out = nullptr;
  if (providers.empty()) return S_OK;
  auto* array = SafeArrayCreateVector(VT_UNKNOWN, 0, ULONG(providers.size()));
  if (!array) return E_OUTOFMEMORY;
  for (LONG i = 0; i < LONG(providers.size()); ++i) {
    const auto result = SafeArrayPutElement(array, &i, providers[i].get());
    if (FAILED(result)) {
      SafeArrayDestroy(array);
      return result;
    }
  }
  *out = array;
  return S_OK;
}

struct ValueProvider : winrt::implements<ValueProvider, IInspectable, IValueProvider, winrt::non_agile> {
  ValueProvider(std::shared_ptr<AccessibilityTree> tree, peach_node node)
      : tree_(std::move(tree)), node_(node) {}

  HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR) noexcept override {
    return tree_->core ? UIA_E_NOTSUPPORTED : UIA_E_ELEMENTNOTAVAILABLE;
  }

  HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) noexcept override try {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    peach_accessibility_record record{};
    if (peach_accessibility_read(tree_->core, node_, &record) != PEACH_OK)
      return UIA_E_ELEMENTNOTAVAILABLE;
    *out = copyBstr(record.value.len ? std::string_view(record.value.utf8, record.value.len) : std::string_view{});
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) noexcept override {
    if (!out) return E_POINTER;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = TRUE;
    return S_OK;
  }

 private:
  std::shared_ptr<AccessibilityTree> tree_;
  peach_node node_;
};

template <typename T, typename... Interfaces>
class Provider : public winrt::implements<T, IInspectable, IRawElementProviderSimple,
    IRawElementProviderFragment, Interfaces..., winrt::non_agile> {
 public:
  Provider(std::shared_ptr<AccessibilityTree> tree, peach_node node)
      : tree_(std::move(tree)), node_(node) {}

  HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) noexcept override {
    *out = ProviderOptions(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) noexcept override try {
    *out = nullptr;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    if (!node_) *out = tree_->island.GetAutomationHostProvider().template as<IRawElementProviderSimple>().detach();
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID, IUnknown** out) noexcept override {
    *out = nullptr;
    return tree_->core ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
  }

  HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID id, VARIANT* out) noexcept override try {
    VariantInit(out);
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    tree_->read();
    auto it = tree_->nodes.find(node_);
    if (it == tree_->nodes.end() && node_) return UIA_E_ELEMENTNOTAVAILABLE;
    if (id == UIA_ControlTypePropertyId) {
      out->vt = VT_I4;
      out->lVal = node_ ? it->second.type : UIA_DocumentControlTypeId;
      return S_OK;
    }
    if (id == UIA_IsContentElementPropertyId || id == UIA_IsControlElementPropertyId) {
      out->vt = VT_BOOL;
      out->boolVal = VARIANT_TRUE;
      return S_OK;
    }
    if (!node_) return S_OK;
    peach_accessibility_record record{};
    peach_accessibility_read(tree_->core, node_, &record);
    const auto semantic = semanticRole(record);
    switch (id) {
      case UIA_NamePropertyId:
      case UIA_HelpTextPropertyId: {
        const auto read = id == UIA_NamePropertyId ? peach_accessibility_label : peach_accessibility_description;
        std::string text(read(tree_->core, node_, nullptr, 0), '\0');
        if (!text.empty()) {
          read(tree_->core, node_, text.data(), text.size());
          setText(out, text);
        }
        break;
      }
      case UIA_AutomationIdPropertyId:
        if (record.identifier.len) setText(out, {record.identifier.utf8, record.identifier.len});
        break;
      case UIA_AriaRolePropertyId:
        if (!semantic.empty() && semantic != "generic" && semantic != "none")
          setText(out, semantic == "image" ? "img" : semantic);
        break;
      case UIA_AriaPropertiesPropertyId:
        if (const auto properties = ariaProperties(record); !properties.empty())
          setText(out, properties);
        break;
      case UIA_LabeledByPropertyId:
        for (const auto target : tree_->relations.targets(tree_->core, node_, record, PEACH_ACCESSIBILITY_LABELLED_BY)) {
          if (auto provider = relationProvider(tree_, target)) {
            out->punkVal = provider.detach();
            out->vt = VT_UNKNOWN;
            break;
          }
        }
        break;
      case UIA_DescribedByPropertyId:
      case UIA_ControllerForPropertyId: {
        const bool description = id == UIA_DescribedByPropertyId;
        auto targets = tree_->relations.targets(tree_->core, node_, record,
            description ? PEACH_ACCESSIBILITY_DESCRIBED_BY : PEACH_ACCESSIBILITY_CONTROLS);
        if (description && isInvalidRecord(record))
          for (const auto target : tree_->relations.targets(tree_->core, node_, record, PEACH_ACCESSIBILITY_ERROR_MESSAGE))
            if (std::find(targets.begin(), targets.end(), target) == targets.end()) targets.push_back(target);
        std::vector<winrt::com_ptr<IRawElementProviderSimple>> providers;
        for (const auto target : targets)
          if (auto provider = relationProvider(tree_, target)) providers.push_back(std::move(provider));
        const auto result = providerArray(providers, &out->parray);
        if (out->parray) out->vt = VT_ARRAY | VT_UNKNOWN;
        return result;
      }
      case UIA_IsDialogPropertyId:
        if (semantic == "dialog" || semantic == "alertdialog" || (record.flags & PEACH_ACCESSIBILITY_MODAL)) {
          out->vt = VT_BOOL;
          out->boolVal = VARIANT_TRUE;
        }
        break;
      case UIA_IsRequiredForFormPropertyId:
        if (record.required_state || record.required) {
          out->vt = VT_BOOL;
          out->boolVal = (record.required_state == PEACH_ACCESSIBILITY_STATE_TRUE ||
              (!record.required_state && record.required)) ? VARIANT_TRUE : VARIANT_FALSE;
        }
        break;
      case UIA_IsDataValidForFormPropertyId:
        if (record.invalid_state || record.invalid) {
          out->vt = VT_BOOL;
          out->boolVal = isInvalidRecord(record) ? VARIANT_FALSE : VARIANT_TRUE;
        }
        break;
      case UIA_OrientationPropertyId:
        if (record.orientation) {
          out->vt = VT_I4;
          out->lVal = record.orientation == PEACH_ACCESSIBILITY_ORIENTATION_VERTICAL
              ? OrientationType_Vertical : OrientationType_Horizontal;
        }
        break;
      case UIA_PositionInSetPropertyId:
        if (record.position_in_set) {
          out->vt = VT_I4;
          out->lVal = LONG(record.position_in_set);
        }
        break;
      case UIA_SizeOfSetPropertyId:
        if (record.set_size > 0) {
          out->vt = VT_I4;
          out->lVal = LONG(record.set_size);
        }
        break;
      case UIA_HeadingLevelPropertyId: {
        static constexpr LONG levels[]{
            HeadingLevel1, HeadingLevel2, HeadingLevel3, HeadingLevel4,
            HeadingLevel5, HeadingLevel6, HeadingLevel7, HeadingLevel8, HeadingLevel9};
        if (record.level >= 1 && record.level <= std::size(levels)) {
          out->vt = VT_I4;
          out->lVal = levels[record.level - 1];
        }
        break;
      }
      case UIA_LiveSettingPropertyId:
        if (record.flags & PEACH_ACCESSIBILITY_LIVE_ASSERTIVE) {
          out->vt = VT_I4;
          out->lVal = LiveSetting::Assertive;
        } else if (record.flags & PEACH_ACCESSIBILITY_LIVE_POLITE) {
          out->vt = VT_I4;
          out->lVal = LiveSetting::Polite;
        } else if (record.live_off) {
          out->vt = VT_I4;
          out->lVal = LiveSetting::Off;
        }
        break;
      case UIA_IsEnabledPropertyId:
      case UIA_IsKeyboardFocusablePropertyId:
      case UIA_HasKeyboardFocusPropertyId: {
        const bool enabled = !(record.flags & PEACH_ACCESSIBILITY_DISABLED);
        const auto value = id == UIA_IsEnabledPropertyId ? enabled :
            id == UIA_IsKeyboardFocusablePropertyId
                ? enabled && (peach_focus_tabbable(tree_->core, node_) != 0 ||
                      (record.flags & PEACH_ACCESSIBILITY_ACTIVATE))
                : peach_focus_current(tree_->core, tree_->surface, nullptr) == node_;
        out->vt = VT_BOOL;
        out->boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
        break;
      }
    }
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** out) noexcept override try {
    *out = nullptr;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    tree_->read();
    const auto entry = tree_->nodes.find(node_);
    if (entry == tree_->nodes.end()) return node_ ? UIA_E_ELEMENTNOTAVAILABLE : S_OK;
    const auto& [parent, type, children] = entry->second;
    if (direction == NavigateDirection_Parent && node_) *out = fragment(tree_, parent).detach();
    if ((direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild) && !children.empty())
      *out = fragment(tree_, direction == NavigateDirection_FirstChild ? children.front() : children.back()).detach();
    if (node_ && (direction == NavigateDirection_NextSibling || direction == NavigateDirection_PreviousSibling)) {
      const auto& siblings = tree_->nodes.at(parent).children;
      const auto current = std::find(siblings.begin(), siblings.end(), node_);
      const auto next = current - siblings.begin() + (direction == NavigateDirection_NextSibling ? 1 : -1);
      if (next >= 0 && size_t(next) < siblings.size()) *out = fragment(tree_, siblings[next]).detach();
    }
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) noexcept override {
    *out = nullptr;
    if (!node_) return S_OK;
    int ids[]{UiaAppendRuntimeId, int(node_), int(node_ >> 32)};
    auto* array = SafeArrayCreateVector(VT_I4, 0, std::size(ids));
    if (!array) return E_OUTOFMEMORY;
    for (LONG i = 0; i < LONG(std::size(ids)); ++i) SafeArrayPutElement(array, &i, &ids[i]);
    *out = array;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) noexcept override {
    *out = {};
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    POINT origin{};
    ClientToScreen(tree_->hwnd, &origin);
    if (node_) {
      peach_rect bounds{};
      if (peach_node_bounding_client_rect(tree_->core, node_, &bounds) != PEACH_OK)
        return UIA_E_ELEMENTNOTAVAILABLE;
      const double scale = tree_->scale;
      *out = {origin.x + bounds.x * scale, origin.y + bounds.y * scale,
          bounds.width * scale, bounds.height * scale};
    } else {
      RECT bounds{};
      GetClientRect(tree_->hwnd, &bounds);
      *out = {double(origin.x), double(origin.y), double(bounds.right), double(bounds.bottom)};
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) noexcept override try {
    *out = nullptr;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    if (node_) return S_OK;
    return providerArray(tree_->controls->automationProviders(), out);
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE SetFocus() noexcept override {
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    peach_focus_change change{};
    return peach_focus_set(tree_->core, tree_->surface, node_, PEACH_FOCUS_ORIGIN_KEYBOARD, &change) == PEACH_OK
        ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
  }

  HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) noexcept override try {
    *out = nullptr;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = node_ ? root(tree_).detach() : this->get_strong().template as<IRawElementProviderFragmentRoot>().detach();
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

 protected:
  std::shared_ptr<AccessibilityTree> tree_;
  peach_node node_;
};

struct Element : Provider<Element, IInvokeProvider, IToggleProvider, ISelectionItemProvider,
    IExpandCollapseProvider, IRangeValueProvider> {
  using Provider::Provider;

  HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown** out) noexcept override try {
    *out = nullptr;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status))
      return status == UIA_E_ELEMENTNOTAVAILABLE && !tree_->core ? status : S_OK;
    if (id == UIA_InvokePatternId && (record.flags & PEACH_ACCESSIBILITY_ACTIVATE))
      *out = this->get_strong().as<IInvokeProvider>().detach();
    else if (id == UIA_TogglePatternId && hasToggle(record))
      *out = this->get_strong().as<IToggleProvider>().detach();
    else if (id == UIA_SelectionItemPatternId && hasSelectionItem(record))
      *out = this->get_strong().as<ISelectionItemProvider>().detach();
    else if (id == UIA_ExpandCollapsePatternId && hasExpandCollapse(record))
      *out = this->get_strong().as<IExpandCollapseProvider>().detach();
    else if (id == UIA_RangeValuePatternId && record.has_range)
      *out = this->get_strong().as<IRangeValueProvider>().detach();
    else if (id == UIA_ValuePatternId && record.value.len)
      *out = winrt::make<ValueProvider>(tree_, node_).as<IValueProvider>().detach();
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE Invoke() noexcept override {
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    return activate(record);
  }

  HRESULT STDMETHODCALLTYPE Toggle() noexcept override {
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    return activate(record);
  }

  HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (record.pressed) {
      *out = record.pressed == PEACH_ACCESSIBILITY_PRESSED_MIXED ? ToggleState_Indeterminate :
          record.pressed == PEACH_ACCESSIBILITY_PRESSED_TRUE ? ToggleState_On : ToggleState_Off;
    } else {
      *out = (record.flags & PEACH_ACCESSIBILITY_MIXED) ? ToggleState_Indeterminate :
          (record.flags & PEACH_ACCESSIBILITY_CHECKED) ? ToggleState_On : ToggleState_Off;
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Select() noexcept override {
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (record.flags & PEACH_ACCESSIBILITY_DISABLED) return UIA_E_ELEMENTNOTENABLED;
    return isSelected(record) ? S_OK : activate(record);
  }

  HRESULT STDMETHODCALLTYPE AddToSelection() noexcept override { return Select(); }

  HRESULT STDMETHODCALLTYPE RemoveFromSelection() noexcept override {
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (record.flags & PEACH_ACCESSIBILITY_DISABLED) return UIA_E_ELEMENTNOTENABLED;
    if (!isSelected(record)) return S_OK;
    if (isRadio(record)) return UIA_E_INVALIDOPERATION;
    return activate(record);
  }

  HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    *out = isSelected(record) ? TRUE : FALSE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** out) noexcept override try {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    tree_->read();
    auto entry = tree_->nodes.find(node_);
    if (entry == tree_->nodes.end()) return UIA_E_ELEMENTNOTAVAILABLE;
    for (peach_node ancestor = entry->second.parent; ancestor;) {
      const auto found = tree_->nodes.find(ancestor);
      if (found == tree_->nodes.end()) break;
      if (isSelectionContainer(found->second.type)) {
        *out = fragment(tree_, ancestor).as<IRawElementProviderSimple>().detach();
        return S_OK;
      }
      ancestor = found->second.parent;
    }
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE Expand() noexcept override {
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (record.flags & PEACH_ACCESSIBILITY_DISABLED) return UIA_E_ELEMENTNOTENABLED;
    return (record.flags & PEACH_ACCESSIBILITY_EXPANDED) ? S_OK : activate(record);
  }

  HRESULT STDMETHODCALLTYPE Collapse() noexcept override {
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (record.flags & PEACH_ACCESSIBILITY_DISABLED) return UIA_E_ELEMENTNOTENABLED;
    return (record.flags & PEACH_ACCESSIBILITY_EXPANDED) ? activate(record) : S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    *out = (record.flags & PEACH_ACCESSIBILITY_EXPANDED)
        ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE SetValue(double value) noexcept override {
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (!record.has_range) return UIA_E_ELEMENTNOTAVAILABLE;
    if (!std::isfinite(value) || value < record.range[0] || value > record.range[1]) return E_INVALIDARG;
    if (record.flags & PEACH_ACCESSIBILITY_DISABLED) return UIA_E_ELEMENTNOTENABLED;
    // peach_accessibility_perform carries only step actions, not an absolute numeric target.
    return UIA_E_INVALIDOPERATION;
  }

  HRESULT STDMETHODCALLTYPE get_Value(double* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (!record.has_range) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = record.range[2];
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (!record.has_range) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = TRUE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_Maximum(double* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (!record.has_range) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = record.range[1];
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_Minimum(double* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (!record.has_range) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = record.range[0];
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_LargeChange(double* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (!record.has_range) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = std::max(0.0, record.range[1] - record.range[0]) / 10.0;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE get_SmallChange(double* out) noexcept override {
    if (!out) return E_POINTER;
    peach_accessibility_record record{};
    if (const auto status = readRecord(record); FAILED(status)) return status;
    if (!record.has_range) return UIA_E_ELEMENTNOTAVAILABLE;
    *out = std::max(0.0, record.range[1] - record.range[0]) / 20.0;
    return S_OK;
  }

 private:
  HRESULT readRecord(peach_accessibility_record& record) const noexcept {
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    return peach_accessibility_read(tree_->core, node_, &record) == PEACH_OK
        ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
  }

  HRESULT activate(const peach_accessibility_record& record) const noexcept {
    if (record.flags & PEACH_ACCESSIBILITY_DISABLED) return UIA_E_ELEMENTNOTENABLED;
    return peach_accessibility_perform(tree_->core, node_, PEACH_ACCESSIBILITY_ACTION_ACTIVATE) == PEACH_OK
        ? S_OK : UIA_E_ELEMENTNOTENABLED;
  }
};

struct Root : Provider<Root, IRawElementProviderFragmentRoot> {
  explicit Root(const std::shared_ptr<AccessibilityTree>& tree) : Provider(tree, 0) {}

  HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y,
      IRawElementProviderFragment** out) noexcept override try {
    *out = nullptr;
    if (!tree_->core || !tree_->surface) return UIA_E_ELEMENTNOTAVAILABLE;
    tree_->read();
    POINT origin{};
    ClientToScreen(tree_->hwnd, &origin);
    const auto hit = peach_mount_hit_test(tree_->core, tree_->surface,
        (x - origin.x) / tree_->scale, (y - origin.y) / tree_->scale);
    if (auto provider = tree_->controls->automationProvider(hit))
      return provider->ElementProviderFromPoint(x, y, out);
    const auto owner = tree_->owners.find(hit);
    *out = fragment(tree_, owner != tree_->owners.end() ? owner->second : 0).detach();
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

  HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) noexcept override try {
    *out = nullptr;
    if (!tree_->core || !tree_->surface) return UIA_E_ELEMENTNOTAVAILABLE;
    tree_->read();
    const auto focus = peach_focus_current(tree_->core, tree_->surface, nullptr);
    if (auto provider = tree_->controls->automationProvider(focus)) return provider->GetFocus(out);
    if (focus && tree_->nodes.contains(focus)) *out = fragment(tree_, focus).detach();
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }
};

winrt::com_ptr<IRawElementProviderFragmentRoot> root(const std::shared_ptr<AccessibilityTree>& tree) {
  return winrt::make<Root>(tree).as<IRawElementProviderFragmentRoot>();
}

winrt::com_ptr<IRawElementProviderFragment> fragment(const std::shared_ptr<AccessibilityTree>& tree, peach_node node) {
  return node ? winrt::make<Element>(tree, node).as<IRawElementProviderFragment>()
      : root(tree).as<IRawElementProviderFragment>();
}

}  // namespace

void Accessibility::attach(peach_core* core, HWND hwnd, const ContentIsland& island, const Controls& controls) {
  tree_ = std::make_shared<AccessibilityTree>();
  tree_->core = core;
  tree_->hwnd = hwnd;
  tree_->island = island;
  tree_->controls = &controls;
  auto provider = winrt::make<Root>(tree_);
  providerRequested_ = island.AutomationProviderRequested([provider](auto const&, auto const& args) {
    args.AutomationProvider(provider);
    args.Handled(true);
  });
}

void Accessibility::update(peach_surface surface, double scale) {
  tree_->surface = surface;
  tree_->scale = scale;
  tree_->dirty = true;
}

void Accessibility::close() {
  if (!tree_) return;
  if (providerRequested_.value) tree_->island.AutomationProviderRequested(providerRequested_);
  providerRequested_ = {};
  tree_->core = nullptr;
  tree_->island = nullptr;
  tree_.reset();
}

}  // namespace peach::windows_host
