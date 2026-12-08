#include "Accessibility.h"
#include "Controls.h"

#include <winrt/Windows.Foundation.h>

#include "../peach_core_accessibility.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace peach::windows_host {
using winrt::Windows::Foundation::IInspectable;
using winrt::Microsoft::UI::Content::ContentIsland;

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

  void read() {
    if (!dirty || !core || !surface) return;
    dirty = false;
    nodes.clear();
    nodes.try_emplace(0);
    struct Placement { peach_node parent; bool hidden; };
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
      if (hidden || (record.flags & PEACH_ACCESSIBILITY_EXCLUDED)) return;
      CONTROLTYPEID type = UIA_GroupControlTypeId;
      static constexpr CONTROLTYPEID roles[]{
          UIA_TextControlTypeId, UIA_ButtonControlTypeId, UIA_HyperlinkControlTypeId,
          UIA_ImageControlTypeId, UIA_TextControlTypeId, UIA_TextControlTypeId,
          UIA_EditControlTypeId, UIA_SliderControlTypeId, UIA_CheckBoxControlTypeId,
          UIA_ButtonControlTypeId, UIA_TabItemControlTypeId, UIA_TextControlTypeId,
          UIA_CheckBoxControlTypeId, UIA_RadioButtonControlTypeId, UIA_ButtonControlTypeId,
          UIA_TabControlTypeId, UIA_ProgressBarControlTypeId};
      if (record.role && record.role < std::size(roles)) type = roles[record.role];
      else if (record.flags & PEACH_ACCESSIBILITY_ACTIVATE) type = UIA_ButtonControlTypeId;
      else if (mount->kind == PEACH_NODE_TEXT) type = UIA_TextControlTypeId;
      else if (!record.label.len &&
          !(record.flags & (PEACH_ACCESSIBILITY_ELEMENT | PEACH_ACCESSIBILITY_GROUP))) return;
      if (type == UIA_TextControlTypeId && !peach_accessibility_label(tree.core, mount->node, nullptr, 0)) return;
      tree.nodes.emplace(mount->node, Node{parent.parent, type, {}});
      tree.nodes.at(parent.parent).children.push_back(mount->node);
      placement.parent = mount->node;
    }, &visit);
  }
};

namespace {

winrt::com_ptr<IRawElementProviderFragment> fragment(const std::shared_ptr<AccessibilityTree>&, peach_node);
winrt::com_ptr<IRawElementProviderFragmentRoot> root(const std::shared_ptr<AccessibilityTree>&);

void setText(VARIANT* out, std::string_view utf8) {
  const auto wide = winrt::to_hstring(utf8);
  out->bstrVal = SysAllocStringLen(wide.data(), wide.size());
  if (!out->bstrVal) throw std::bad_alloc();
  out->vt = VT_BSTR;
}

template <typename T, typename Interface>
class Provider : public winrt::implements<T, IInspectable, IRawElementProviderSimple,
    IRawElementProviderFragment, Interface, winrt::non_agile> {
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

  HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID id, IUnknown** out) noexcept override try {
    *out = nullptr;
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
    peach_accessibility_record record{};
    if (node_ && id == UIA_InvokePatternId &&
        peach_accessibility_read(tree_->core, node_, &record) == PEACH_OK &&
        (record.flags & PEACH_ACCESSIBILITY_ACTIVATE))
      *out = this->get_strong().template as<IInvokeProvider>().detach();
    return S_OK;
  } catch (...) { return winrt::to_hresult(); }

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
      case UIA_IsEnabledPropertyId:
      case UIA_IsKeyboardFocusablePropertyId:
      case UIA_HasKeyboardFocusPropertyId: {
        const bool enabled = !(record.flags & PEACH_ACCESSIBILITY_DISABLED);
        const auto value = id == UIA_IsEnabledPropertyId ? enabled :
            id == UIA_IsKeyboardFocusablePropertyId ? enabled && (record.flags & PEACH_ACCESSIBILITY_ACTIVATE) :
            peach_focus_current(tree_->core, tree_->surface, nullptr) == node_;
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
    const auto providers = tree_->controls->automationProviders();
    if (providers.empty()) return S_OK;
    auto* array = SafeArrayCreateVector(VT_UNKNOWN, 0, providers.size());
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

struct Element : Provider<Element, IInvokeProvider> {
  using Provider::Provider;

  HRESULT STDMETHODCALLTYPE Invoke() noexcept override {
    if (!tree_->core) return UIA_E_ELEMENTNOTAVAILABLE;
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
    *out = fragment(tree_, tree_->nodes.contains(hit) ? hit : 0).detach();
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
