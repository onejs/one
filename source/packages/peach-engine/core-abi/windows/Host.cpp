#include "SystemHeaders.h"

#include <commctrl.h>
#include <delayimp.h>
#include <node_api.h>
#include <roapi.h>
#include <shobjidl.h>
#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>

#include <dawn/native/D3DBackend.h>
#include "../gpu/dawn_init.h"

#include "../peach_core_gpu.h"
#include "../input/host_scroll.h"
#include "../native/NapiTest.h"
#include "../mount/stream.h"
#include "../native/NapiCoreValue.h"
#include "../native/VirtualViewTracker.h"
#include "../../native/core/containers/desktop_record.h"
#include "../peach_core_css.h"
#include "../peach_core_image.h"
#include "../mount/PeachMeasurement.h"
#include "../peach_core_mount.h"
#include "Accessibility.h"
#include "Controls.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace {
using namespace winrt;
namespace composition = winrt::Microsoft::UI::Composition;
namespace content = winrt::Microsoft::UI::Content;
namespace dispatch = winrt::Microsoft::UI::Dispatching;
namespace input = winrt::Microsoft::UI::Input;
namespace windowing = winrt::Microsoft::UI::Windowing;
namespace xaml = winrt::Microsoft::UI::Xaml;

struct XamlApplication : xaml::ApplicationT<XamlApplication, xaml::Markup::IXamlMetadataProvider> {
  xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider metadata;
  xaml::Markup::IXamlType GetXamlType(winrt::Windows::UI::Xaml::Interop::TypeName const& name) {
    return metadata.GetXamlType(name);
  }
  xaml::Markup::IXamlType GetXamlType(hstring const& name) { return metadata.GetXamlType(name); }
  com_array<xaml::Markup::XmlnsDefinition> GetXmlnsDefinitions() {
    return metadata.GetXmlnsDefinitions();
  }
};

void check(peach_status status, const char* operation) {
  if (status != PEACH_OK)
    throw std::runtime_error(std::string(operation) + " failed: " + std::to_string(status));
}

// bun's ui thread uses the winrt classes declared in the addon's manifest.
class RuntimeContext {
 public:
  RuntimeContext() {
    static const char anchor = 0;
    HMODULE module = nullptr;
    check_bool(GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&anchor), &module));
    ACTCTXW manifest{};
    manifest.cbSize = sizeof(manifest);
    manifest.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    manifest.lpResourceName = ISOLATIONAWARE_MANIFEST_RESOURCE_ID;
    manifest.hModule = module;
    const auto context = CreateActCtxW(&manifest);
    check_bool(context != INVALID_HANDLE_VALUE);
    context_.reset(context);
    check_bool(ActivateActCtx(context_.get(), &cookie_));
    const auto apartment = RoInitialize(RO_INIT_SINGLETHREADED);
    if (FAILED(apartment)) {
      DeactivateActCtx(0, cookie_);
      throw_hresult(apartment);
    }
  }

  ~RuntimeContext() {
    RoUninitialize();
    DeactivateActCtx(0, cookie_);
  }

  RuntimeContext(const RuntimeContext&) = delete;
  RuntimeContext& operator=(const RuntimeContext&) = delete;

 private:
  std::unique_ptr<void, decltype(&ReleaseActCtx)> context_{nullptr, ReleaseActCtx};
  ULONG_PTR cookie_ = 0;
};

bool writeClipboard(std::string_view value) {
  using namespace winrt::Windows::ApplicationModel::DataTransfer;
  DataPackage data;
  data.SetText(to_hstring(value));
  if (!Clipboard::SetContentWithOptions(data, nullptr)) return false;
  Clipboard::Flush();
  return true;
}

class Host {
 public:
  explicit Host(napi_env env) : env_(env) {}
  ~Host() {
    // WinUI still reports the pointer leaving while it shuts down, after the core is gone
    surface_ = 0;
    if (events_) napi_delete_reference(env_, std::exchange(events_, nullptr));
    virtualViews_.clear();
    accessibility_.close();
    controls_.close();
    if (swapchain_ && width_ && height_) swapchain_.Unconfigure();
    swapchain_ = nullptr;
    if (core_) {
      peach::core_calls::detach(core_);
      peach_core_destroy(core_);
    }
    if (renderLink_) renderLink_.Close();
    if (renderIsland_) renderIsland_.Close();
    if (bridge_) bridge_.Close();
    if (window_ && !closed_) window_.Destroy();
    if (manager_) manager_.Close();
    if (queue_) queue_.ShutdownQueue();
  }

  void open(const hstring& title, bool software, const char*& stage) {
    stage = "create DispatcherQueue";
    queue_ = dispatch::DispatcherQueueController::CreateOnCurrentThread();
    stage = "create Composition island";
    compositor_ = composition::Compositor();
    root_ = compositor_.CreateContainerVisual();
    island_ = content::ContentIsland::Create(root_);
    window_ = windowing::AppWindow::Create();
    hwnd_ = winrt::Microsoft::UI::GetWindowFromWindowId(window_.Id());
    check_bool(SetWindowSubclass(hwnd_, settingsChanged, 0, reinterpret_cast<DWORD_PTR>(this)));
    window_.Title(title);
    // the system cascades new windows past the desktop edge on small test displays.
    if (GetEnvironmentVariableW(L"ONE_TEST_CONNECTION", nullptr, 0)) {
      RECT area{};
      check_bool(SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0));
      window_.MoveAndResize({area.left, area.top, std::min(960L, area.right - area.left),
          std::min(640L, area.bottom - area.top)});
    } else {
      window_.Resize({960, 640});
    }
    window_.AssociateWithDispatcherQueue(queue_.DispatcherQueue());
    window_.Closing([this](auto const&, auto const& args) {
      args.Cancel(true);
      closing_ = true;
    });
    window_.Destroying([this](auto const&, auto const&) { closed_ = true; });
    bridge_ = content::DesktopChildSiteBridge::Create(compositor_, window_.Id());
    bridge_.ResizePolicy(content::ContentSizePolicy::ResizeContentToParentWindow);
    bridge_.Connect(island_);
    stage = "initialize WinUI";
    app_ = make<XamlApplication>();
    manager_ = xaml::Hosting::WindowsXamlManager::InitializeForCurrentThread();
    app_.Resources().MergedDictionaries().Append(xaml::Controls::XamlControlsResources());

    placement_ = compositor_.CreateContainerVisual();
    root_.Children().InsertAtBottom(placement_);
    panel_ = xaml::Controls::SwapChainPanel();
    panel_.ActualThemeChanged([this](const auto&, const auto&) { themeChanged_ = true; });
    pointerGrid_ = xaml::Controls::Grid();
    pointerGrid_.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{}));
    panel_.Children().Append(pointerGrid_);
    xaml::Controls::Canvas controlLayer;
    panel_.Children().Append(controlLayer);
    renderIsland_ = xaml::XamlIsland();
    renderIsland_.Content(panel_);
    renderLink_ = content::ChildSiteLink::Create(island_, placement_);
    renderLink_.AutomationOption(content::ContentAutomationOptions::FrameworkBased);
    renderLink_.Connect(renderIsland_.ContentIsland());
    stage = "initialize Dawn";
    createDevice(software);

    stage = "initialize One core";
    peach_host_services services{};
    services.user = this;
    services.now_ms = [](void* user) { return static_cast<Host*>(user)->time_; };
    services.load_resource = [](void* user, peach_resource resource, const char* url, size_t length) {
      static_cast<Host*>(user)->emit(resource, "resource", {url, length});
    };
    check(peach_core_create(&services, &core_), "create core");
    peach_core_resource_canceller(core_, [](void* user, peach_resource resource) {
      static_cast<Host*>(user)->emit(resource, "resource", "");
    }, this);
    check(peach::napi::attachGestures(core_, env_), "install gesture pointers");
    peach::core_calls::attach(core_, {this, [](void* user, const peach::core_calls::Value& function,
        std::span<const peach::core_calls::Value> args, peach::core_calls::Value& result) {
      return peach::napi::invokeHeld(static_cast<Host*>(user)->env_, function, args, result);
    }, [](void*, std::string_view selection) { writeClipboard(selection); }});
    peach_css_set_dom_capabilities(core_, PEACH_DOM_OPENS_LINKS);
    // a leaf takes its css size or a mounted spinner's intrinsic size; without a measurer it lays out as empty text
    const peach_leaf_measurer leaves{this, [](void* user, peach_node node, double width, peach_measure_mode widthMode,
        double height, peach_measure_mode heightMode, double* measuredWidth, double* measuredHeight) {
      const double intrinsic = static_cast<Host*>(user)->controls_.intrinsicSize(node);
      *measuredWidth = peach::clampMeasure(intrinsic, width, widthMode);
      *measuredHeight = peach::clampMeasure(intrinsic, height, heightMode);
      return PEACH_OK;
    }};
    check(peach_core_set_leaf_measurer(core_, &leaves), "install the leaf measurer");
    controls_.attach(island_, controlLayer, renderLink_, [this](peach_node node, std::string_view name, const auto& props) {
      emit(node, name, to_string(props.Stringify()));
    });
    check(peach_focus_set_native_handler(core_, [](void* user, peach_node node, uint32_t focused) {
      static_cast<Host*>(user)->controls_.focus(node, focused != 0);
    }, this), "install native control focus");
    installPointer();
    keyboard_ = input::InputKeyboardSource::GetForIsland(island_);
    keyboard_.KeyDown([this](auto const&, auto const& args) { key(PEACH_KEY_DOWN, args.VirtualKey(), args); });
    keyboard_.KeyUp([this](auto const&, auto const& args) { key(PEACH_KEY_UP, args.VirtualKey(), args); });
    // the page sees a native control's keys before the control does
    panel_.PreviewKeyDown([this](auto const&, auto const& args) { key(PEACH_KEY_DOWN, args.Key(), args); });
    panel_.PreviewKeyUp([this](auto const&, auto const& args) { key(PEACH_KEY_UP, args.Key(), args); });
    bridgeHwnd_ = winrt::Microsoft::UI::GetWindowFromWindowId(bridge_.WindowId());
    accessibility_.attach(core_, bridgeHwnd_, island_, controls_);
    bridge_.Show();
    window_.Show();
  }

  bool frame(double time) {
    time_ = time;
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      if (message.message == WM_QUIT) return false;
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    if (closing_ || closed_) return false;
    const auto state = appState();
    if (std::exchange(lastState_, state) != state) {
      peach_core_app_state(
          core_,
          state == "active"
              ? PEACH_APP_ACTIVE
              : state == "inactive" ? PEACH_APP_INACTIVE : PEACH_APP_BACKGROUND,
          time);
      emit(0, "appState", state);
    }
    instance_.ProcessEvents();
    if (presentation_->failed) throw std::runtime_error("Windows presentation queue failed");
    if (presentation_->waiting) return true;
    RECT rect{};
    GetClientRect(bridgeHwnd_, &rect);
    const auto width = static_cast<uint32_t>(rect.right - rect.left);
    const auto height = static_cast<uint32_t>(rect.bottom - rect.top);
    const auto scale = std::max(1.0f, island_.RasterizationScale());
    if (!width || !height || state == "background") return true;
    const bool resized = width_ != width || height_ != height || scale_ != scale;
    if (resized || themeChanged_) {
      auto next = metrics_;
      if (resized) {
        width_ = width;
        height_ = height;
        scale_ = scale;
        const auto logicalWidth = width / scale;
        const auto logicalHeight = height / scale;
        placement_.Size({float(width), float(height)});
        renderLink_.ActualSize({logicalWidth, logicalHeight});
        panel_.Width(logicalWidth);
        panel_.Height(logicalHeight);
        next.width = logicalWidth;
        next.height = logicalHeight;
        next.scale = scale;
      }
      if (!surface_ || themeChanged_) {
        themeChanged_ = false;
        next.dark = panel_.ActualTheme() == xaml::ElementTheme::Dark;
        BOOL animations;
        if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0))
          next.reducedMotion = !animations;
        HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW)};
        if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0))
          next.highContrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
      }
      const bool initial = !surface_;
      const bool changed = next != metrics_;
      if (changed) check(metrics_.apply(core_, surface_, next), "apply display settings");
      if (initial) {
        check(peach_gpu_attach(core_, surface_, device_.Get(), WGPUTextureFormat_BGRA8Unorm), "attach Graphite");
        peach_txn* txn;
        check(peach_txn_begin(core_, surface_, &txn), "begin root");
        peach_node node;
        check(peach_txn_create(txn, PEACH_NODE_BOX, &node), "create root");
        check(peach_surface_set_root(core_, surface_, node), "set root");
        check(peach_txn_commit(txn), "commit root");
      } else if (changed) emit(0, "deviceMetrics", "");
    }
    if (resized) {
      wgpu::SurfaceConfiguration configuration;
      configuration.device = device_;
      configuration.format = wgpu::TextureFormat::BGRA8Unorm;
      configuration.usage = usages;
      configuration.alphaMode = wgpu::CompositeAlphaMode::Opaque;
      configuration.presentMode = wgpu::PresentMode::Fifo;
      configuration.width = width;
      configuration.height = height;
      swapchain_.Configure(&configuration);
    }
    check(peach_core_frame(core_, surface_, time), "frame");
    controls_.layout(core_, surface_);
    updateVirtualViews();
    accessibility_.update(surface_, scale_);
    uint32_t due = 0;
    check(peach_gpu_compose_due(core_, surface_, &due), "check Graphite frame");
    if (!due && !resized && presented_) return true;
    wgpu::SurfaceTexture texture;
    swapchain_.GetCurrentTexture(&texture);
    switch (texture.status) {
      case wgpu::SurfaceGetCurrentTextureStatus::Timeout:
        return true;
      case wgpu::SurfaceGetCurrentTextureStatus::Outdated:
        width_ = 0;
        return true;
      case wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal:
      case wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal:
        break;
      default:
        throw std::runtime_error("Dawn surface texture failed: " + std::to_string(unsigned(texture.status)));
    }
    check(peach_gpu_compose(core_, surface_, texture.texture.Get(), time), "compose Graphite frame");
    if (swapchain_.Present() != wgpu::Status::Success) throw std::runtime_error("present DXGI frame failed");
    presentation_->waiting = true;
    device_.GetQueue().OnSubmittedWorkDone(wgpu::CallbackMode::AllowProcessEvents,
        [presentation = presentation_](wgpu::QueueWorkDoneStatus status, wgpu::StringView) {
          presentation->failed = status != wgpu::QueueWorkDoneStatus::Success;
          presentation->waiting = false;
        });
    if (!presented_) {
      std::puts("One presented its first Graphite frame");
      std::fflush(stdout);
    }
    presented_ = true;
    return true;
  }

  const peach::desktop::Metrics& metrics() const { return metrics_; }
  void colorScheme(std::string_view scheme) {
    const auto theme = scheme == "dark" ? xaml::ElementTheme::Dark :
        scheme == "light" ? xaml::ElementTheme::Light : xaml::ElementTheme::Default;
    panel_.RequestedTheme(theme);
    controls_.theme(theme);
  }
  bool commandRole(std::string_view role, bool perform) {
    if (role == "close" || role == "quit") {
      if (perform) closing_ = true;
      return true;
    }
    if (role == "minimize") {
      if (const auto presenter = window_.Presenter().try_as<windowing::OverlappedPresenter>()) {
        if (perform) presenter.Minimize();
        return true;
      }
      return false;
    }
    if (role == "zoom") {
      if (const auto presenter = window_.Presenter().try_as<windowing::OverlappedPresenter>()) {
        if (perform) {
          if (presenter.State() == windowing::OverlappedPresenterState::Maximized) presenter.Restore();
          else presenter.Maximize();
        }
        return true;
      }
      return false;
    }
    if (role == "toggleFullScreen") {
      if (perform) {
        const bool full = window_.Presenter().Kind() == windowing::AppWindowPresenterKind::FullScreen;
        window_.SetPresenter(full ? windowing::AppWindowPresenterKind::Default
                                  : windowing::AppWindowPresenterKind::FullScreen);
      }
      return true;
    }
    if (role == "bringAllToFront") {
      if (perform) {
        window_.MoveInZOrderAtTop();
        SetForegroundWindow(hwnd_);
      }
      return true;
    }
    return controls_.commandRole(role, perform);
  }
  peach_core* core() const { return core_; }
  HWND hwnd() const { return hwnd_; }
  peach_surface surface() const { return surface_; }
  double now() const { return time_; }
  bool presented() const { return presented_; }
  void testInput(double x, double y, std::optional<std::string> value) {
    const auto node = peach_mount_hit_test(core_, surface_, x, y);
    if (!node) throw std::runtime_error("the target is outside the window");
    if (controls_.contains(node)) {
      controls_.testInput(node, value);
    } else {
      if (value) throw std::runtime_error("the target is not an editable control");
      check(peach_input_pointer(core_, surface_, PEACH_POINTER_DOWN, 1, x, y, time_), "press");
      check(peach_input_pointer(core_, surface_, PEACH_POINTER_UP, 1, x, y, time_), "release");
    }
  }
  std::string_view appState() const {
    if (IsIconic(hwnd_)) return "background";
    return GetAncestor(GetForegroundWindow(), GA_ROOTOWNER) == hwnd_ ? "active" : "inactive";
  }
  void notifyFrame() {
    if (peach_core_pending_events(core_) || peach_value_take_changed(core_, 0)) emit(0, "frame", "");
  }
  void eventListener(napi_value callback) {
    if (events_) napi_delete_reference(env_, std::exchange(events_, nullptr));
    napi_create_reference(env_, callback, 1, &events_);
  }
  peach::windows_host::Controls& controls() { return controls_; }
  peach_vector::PathCommands& paths() { return paths_; }
  void virtualView(peach_node node, bool initialHidden, int renderState) {
    virtualViews_.configure(node, initialHidden, renderState);
  }

 private:
  struct Presentation {
    bool waiting = false;
    bool failed = false;
  };
  static constexpr auto usages = wgpu::TextureUsage::RenderAttachment |
      wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc;

  void emit(peach_node node, std::string_view name, std::string_view data);

  void updateVirtualViews() {
    if (virtualViews_.empty()) return;
    using namespace winrt::Windows::Data::Json;
    const auto rectJson = [](const peach_rect& box) {
      JsonObject obj;
      obj.SetNamedValue(L"x", JsonValue::CreateNumberValue(box.x));
      obj.SetNamedValue(L"y", JsonValue::CreateNumberValue(box.y));
      obj.SetNamedValue(L"width", JsonValue::CreateNumberValue(box.width));
      obj.SetNamedValue(L"height", JsonValue::CreateNumberValue(box.height));
      return obj;
    };
    virtualViews_.update(core_, [&](peach_node node, const peach_virtual_view_record& record) {
      JsonObject payload;
      payload.SetNamedValue(L"mode", JsonValue::CreateNumberValue(record.mode));
      payload.SetNamedValue(L"targetRect", rectJson(record.target));
      payload.SetNamedValue(L"thresholdRect", rectJson(record.threshold));
      emit(node, "virtualView", to_string(payload.Stringify()));
    });
  }

  void key(peach_key_phase phase, winrt::Windows::System::VirtualKey pressed, const auto& args) {
    if (!surface_) return;
    const auto status = args.KeyStatus();
    peach::windows_host::TranslatedKey translated;
    if (!peach::windows_host::translateWin32Key(
            unsigned(pressed), status.ScanCode, status.IsExtendedKey, translated))
      return;
    const bool repeat = phase == PEACH_KEY_DOWN && status.WasKeyDown;
    peach_key_event event{phase, translated.modifiers, repeat, 0, translated.key.data(),
        translated.key.size(), translated.code.data(), translated.code.size(), time_};
    controls_.editorKey(peach_focus_current(core_, surface_, nullptr), event);
    uint32_t handled = 0;
    peach_input_key(core_, surface_, &event, &handled);
    args.Handled(handled != 0);
  }

  static std::optional<input::InputSystemCursorShape> cssCursorShape(std::string_view name) {
    using Shape = input::InputSystemCursorShape;
    if (name == "pointer" || name == "grab" || name == "grabbing") return Shape::Hand;
    if (name == "text" || name == "vertical-text") return Shape::IBeam;
    if (name == "wait") return Shape::Wait;
    if (name == "progress") return Shape::AppStarting;
    if (name == "crosshair" || name == "cell") return Shape::Cross;
    if (name == "help") return Shape::Help;
    if (name == "not-allowed" || name == "no-drop") return Shape::UniversalNo;
    if (name == "move" || name == "all-scroll") return Shape::SizeAll;
    if (name == "ew-resize" || name == "e-resize" || name == "w-resize" || name == "col-resize")
      return Shape::SizeWestEast;
    if (name == "ns-resize" || name == "n-resize" || name == "s-resize" || name == "row-resize")
      return Shape::SizeNorthSouth;
    if (name == "nesw-resize" || name == "ne-resize" || name == "sw-resize")
      return Shape::SizeNortheastSouthwest;
    if (name == "nwse-resize" || name == "nw-resize" || name == "se-resize")
      return Shape::SizeNorthwestSoutheast;
    return std::nullopt;
  }

  void setCursor(std::optional<input::InputSystemCursorShape> next) {
    if (cursorShape_ == next) return;
    cursorShape_ = next;
    const input::InputCursor cursor = next
        ? input::InputSystemCursor::Create(*next) : input::InputCursor{nullptr};
    pointerGrid_.as<xaml::IUIElementProtected>().ProtectedCursor(cursor);
  }

  void updateCursor(double x, double y) {
    const auto target = peach_mount_hit_test(core_, surface_, x, y);
    const auto style = peach_css_generation(core_);
    if (target == hoverTarget_ && style == hoverStyle_) return;
    hoverTarget_ = target;
    hoverStyle_ = style;
    char name[32]{};
    const auto size = peach_mount_cursor(core_, surface_, target, name, sizeof(name) - 1);
    setCursor(size && size < sizeof(name) ? cssCursorShape({name, size}) : std::nullopt);
  }

  void pointer(peach_pointer_phase phase, const xaml::Input::PointerRoutedEventArgs& args) {
    if (!surface_) return;
    const auto point = args.GetCurrentPoint(pointerGrid_);
    const auto id = point.PointerId();
    const auto p = point.Position();
    if (phase == PEACH_POINTER_DOWN) {
      if (point.Properties().IsRightButtonPressed()) {
        peach_mount_context_menu(core_, surface_, PEACH_NODE_NONE, p.X, p.Y, time_);
        args.Handled(true);
        return;
      }
      if (!point.Properties().IsLeftButtonPressed()) return;
      pointers_.insert(id);
      pointerGrid_.CapturePointer(args.Pointer());
    } else if (!pointers_.contains(id)) {
      if (phase == PEACH_POINTER_MOVE) {
        hoverPointer_ = id;
        peach_input_hover(core_, surface_, PEACH_HOVER_MOVE, id, p.X, p.Y, time_);
        updateCursor(p.X, p.Y);
      }
      return;
    } else if (phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL) {
      pointers_.erase(id);
    }
    peach_input_pointer(core_, surface_, phase, id, p.X, p.Y, time_);
    if ((phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL) && pointers_.empty())
      updateCursor(p.X, p.Y);
    args.Handled(true);
  }

  static LRESULT CALLBACK settingsChanged(HWND hwnd, UINT message, WPARAM w, LPARAM l,
      UINT_PTR id, DWORD_PTR data) {
    if (message == WM_SETTINGCHANGE) reinterpret_cast<Host*>(data)->themeChanged_ = true;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(hwnd, settingsChanged, id);
    return DefSubclassProc(hwnd, message, w, l);
  }

  void installPointer() {
    pointerGrid_.PointerPressed([this](auto const&, auto const& args) { pointer(PEACH_POINTER_DOWN, args); });
    pointerGrid_.PointerMoved([this](auto const&, auto const& args) { pointer(PEACH_POINTER_MOVE, args); });
    pointerGrid_.PointerExited([this](auto const&, const xaml::Input::PointerRoutedEventArgs& args) {
      if (!surface_ || !hoverPointer_) return;
      const auto point = args.GetCurrentPoint(pointerGrid_);
      if (point.PointerId() != *hoverPointer_) return;
      hoverPointer_.reset();
      hoverTarget_ = PEACH_NODE_NONE;
      setCursor(std::nullopt);
      const auto p = point.Position();
      peach_input_hover(core_, surface_, PEACH_HOVER_EXIT, point.PointerId(), p.X, p.Y, time_);
    });
    pointerGrid_.PointerReleased([this](auto const&, auto const& args) { pointer(PEACH_POINTER_UP, args); });
    pointerGrid_.PointerCanceled([this](auto const&, auto const& args) { pointer(PEACH_POINTER_CANCEL, args); });
    pointerGrid_.PointerCaptureLost([this](auto const&, auto const& args) { pointer(PEACH_POINTER_CANCEL, args); });
    pointerGrid_.PointerWheelChanged([this](auto const&, const xaml::Input::PointerRoutedEventArgs& args) {
      if (!surface_) return;
      const auto point = args.GetCurrentPoint(pointerGrid_);
      const auto p = point.Position();
      const auto properties = point.Properties();
      using winrt::Windows::System::VirtualKeyModifiers;
      const auto modifiers = args.KeyModifiers();
      // WinUI reports positive deltas for rightward tilt and upward rotation.
      const bool tilt = properties.IsHorizontalMouseWheel();
      const bool zoom = !tilt && (modifiers & VirtualKeyModifiers::Control) != VirtualKeyModifiers::None;
      const bool shift = (modifiers & VirtualKeyModifiers::Shift) != VirtualKeyModifiers::None;
      const bool horizontal = tilt || (!zoom && shift);
      double delta = properties.MouseWheelDelta() * (tilt ? 1.0 : -1.0);
      if (!zoom) {
        UINT units = 3;
        SystemParametersInfoW(tilt ? SPI_GETWHEELSCROLLCHARS : SPI_GETWHEELSCROLLLINES, 0, &units, 0);
        if (!units) return;
        double offset, page, extent;
        if (!peach_mount_scroll_at(core_, surface_, p.X, p.Y, horizontal, &offset, &page, &extent))
          page = horizontal ? metrics_.width : metrics_.height;
        const double distance = units * peach_core_impl::scrollLine;
        delta *= (distance > page ? peach_core_impl::scrollPage(page) : distance) / WHEEL_DELTA;
      }
      uint32_t held = zoom ? PEACH_WHEEL_PINCH_DELTA_FLAG : 0u;
      args.Handled(peach_input_wheel(core_, surface_, p.X, p.Y,
          horizontal ? delta : 0, horizontal ? 0 : delta, time_, &held) != PEACH_WHEEL_PASSED);
    });
  }

  void createDevice(bool software) {
    instance_ = peach::gpu::createTimedWaitInstance();
    if (!instance_) throw std::runtime_error("create Dawn instance failed");
    wgpu::SurfaceDescriptorFromWindowsWinUISwapChainPanel source;
    source.swapChainPanel = get_abi(panel_);
    wgpu::SurfaceDescriptor surface;
    surface.nextInChain = &source;
    swapchain_ = instance_.CreateSurface(&surface);
    if (!swapchain_) throw std::runtime_error("create WinUI swap chain surface failed");
    static const auto report = [](wgpu::StringView message) {
      std::fprintf(stderr, "D3D12: %.*s\n", int(message.length), message.data);
    };
    wgpu::RequestAdapterOptions options;
    options.backendType = wgpu::BackendType::D3D12;
    options.compatibleSurface = swapchain_;
    dawn::native::d3d::RequestAdapterOptionsLUID softwareAdapter;
    const char* useDxc = "use_dxc";
    wgpu::DawnTogglesDescriptor shaderCompiler;
    if (software) {
      com_ptr<IDXGIFactory4> factory;
      check_hresult(CreateDXGIFactory1(__uuidof(IDXGIFactory4), factory.put_void()));
      com_ptr<IDXGIAdapter1> warp;
      check_hresult(factory->EnumWarpAdapter(__uuidof(IDXGIAdapter1), warp.put_void()));
      DXGI_ADAPTER_DESC1 properties{};
      check_hresult(warp->GetDesc1(&properties));
      softwareAdapter.adapterLUID = properties.AdapterLuid;
      shaderCompiler.enabledToggleCount = 1;
      shaderCompiler.enabledToggles = &useDxc;
      softwareAdapter.nextInChain = &shaderCompiler;
      options.nextInChain = &softwareAdapter;
    }
    std::string adapterError;
    wgpu::Adapter adapter = peach::gpu::requestAdapterSync(instance_, options, &adapterError);
    if (!adapter) {
      if (!adapterError.empty()) report({adapterError.data(), adapterError.size()});
      throw std::runtime_error("no compatible Dawn D3D12 adapter");
    }
    wgpu::DeviceDescriptor descriptor;
    descriptor.SetUncapturedErrorCallback(
        [](const wgpu::Device&, wgpu::ErrorType, wgpu::StringView message) { report(message); });
    std::string deviceError;
    device_ = peach::gpu::requestDeviceSync(instance_, adapter, descriptor, &deviceError);
    if (!device_) {
      if (!deviceError.empty()) report({deviceError.data(), deviceError.size()});
      throw std::runtime_error("create Dawn D3D12 device failed");
    }
  }

  RuntimeContext runtime_;
  dispatch::DispatcherQueueController queue_{nullptr};
  composition::Compositor compositor_{nullptr};
  composition::ContainerVisual root_{nullptr}, placement_{nullptr};
  content::ContentIsland island_{nullptr};
  content::DesktopChildSiteBridge bridge_{nullptr};
  content::ChildSiteLink renderLink_{nullptr};
  windowing::AppWindow window_{nullptr};
  xaml::Application app_{nullptr};
  xaml::Hosting::WindowsXamlManager manager_{nullptr};
  xaml::XamlIsland renderIsland_{nullptr};
  xaml::Controls::SwapChainPanel panel_{nullptr};
  xaml::Controls::Grid pointerGrid_{nullptr};
  input::InputKeyboardSource keyboard_{nullptr};
  HWND hwnd_ = nullptr, bridgeHwnd_ = nullptr;
  wgpu::Instance instance_;
  wgpu::Device device_;
  wgpu::Surface swapchain_;
  std::shared_ptr<Presentation> presentation_ = std::make_shared<Presentation>();
  napi_env env_;
  napi_ref events_ = nullptr;
  peach_core* core_ = nullptr;
  peach_surface surface_ = 0;
  peach::desktop::Metrics metrics_{};
  std::unordered_set<uint32_t> pointers_;
  std::optional<uint32_t> hoverPointer_;
  peach_node hoverTarget_ = PEACH_NODE_NONE;
  uint64_t hoverStyle_ = 0;
  std::optional<input::InputSystemCursorShape> cursorShape_;
  peach::windows_host::Controls controls_;
  peach::windows_host::Accessibility accessibility_;
  peach::native::VirtualViewTracker virtualViews_;
  peach_vector::PathCommands paths_;
  double time_ = 0;
  uint32_t width_ = 0, height_ = 0;
  float scale_ = 0;
  std::string_view lastState_;
  bool closing_ = false, closed_ = false, presented_ = false, themeChanged_ = false;
};

thread_local std::unique_ptr<Host> host;
thread_local napi_env embeddedEnv = nullptr;

using peach::napi::boolean;
using peach::napi::number;
using peach::napi::text;

napi_value array(napi_env env, std::initializer_list<napi_value> values) {
  napi_value result;
  napi_create_array_with_length(env, values.size(), &result);
  uint32_t index = 0;
  for (auto value : values) napi_set_element(env, result, index++, value);
  return result;
}

using peach::napi::Call;

void Host::emit(peach_node node, std::string_view name, std::string_view data) {
  if (!events_) return;
  napi_value callback, receiver;
  napi_get_reference_value(env_, events_, &callback);
  napi_get_undefined(env_, &receiver);
  const napi_value args[] = {peach::napi::handle(env_, node), text(env_, name), text(env_, data)};
  napi_call_function(env_, receiver, callback, std::size(args), args, nullptr);
}

struct HostPromise {
  napi_env env;
  napi_deferred pending = nullptr;

  template<class Convert> void finish(Convert convert, bool failed = false) const {
    if (!host || !pending) return;
    napi_handle_scope scope;
    if (napi_open_handle_scope(env, &scope) != napi_ok) return;
    napi_value result = convert();
    if (!result) {
      result = text(env, "Unable to return the Windows value");
      failed = true;
    }
    if (failed) {
      napi_value error;
      napi_create_error(env, nullptr, result, &error);
      napi_reject_deferred(env, pending, error);
    } else napi_resolve_deferred(env, pending, result);
    napi_close_handle_scope(env, scope);
  }

  void settle(std::optional<std::string_view> value = {}, bool failed = false) const {
    finish([&] {
      if (value) return text(env, *value);
      napi_value result;
      napi_get_undefined(env, &result);
      return result;
    }, failed);
  }
};

using Inspectable = winrt::Windows::Foundation::IInspectable;
struct SdkObject { Inspectable value; };
constexpr napi_type_tag sdkTag{0xa444d7310e104902ull, 0x9e407a126d049a2bull};

napi_value sdkValue(napi_env env, bool value) { return boolean(env, value); }
napi_value sdkValue(napi_env env, const hstring& value) { return text(env, to_string(value)); }

napi_value sdkValue(napi_env env, const Inspectable& value) {
  napi_value result;
  if (!value) {
    napi_get_null(env, &result);
    return result;
  }
  auto object = std::make_unique<SdkObject>(SdkObject{value});
  if (napi_create_object(env, &result) != napi_ok || napi_type_tag_object(env, result, &sdkTag) != napi_ok ||
      napi_wrap(env, result, object.get(), [](napi_env, void* data, void*) {
        delete static_cast<SdkObject*>(data);
      }, nullptr, nullptr) != napi_ok) return nullptr;
  object.release();
  return result;
}

template<class T> T sdkReceiver(const Call& call) {
  bool tagged = false;
  void* object = nullptr;
  if (call.size < 2 || napi_check_object_type_tag(call.env, call.args[1], &sdkTag, &tagged) != napi_ok ||
      !tagged || napi_unwrap(call.env, call.args[1], &object) != napi_ok || !object)
    throw std::invalid_argument("Expected a Windows SDK object");
  return static_cast<SdkObject*>(object)->value.as<T>();
}

hstring sdkString(const Call& call, size_t index) {
  napi_valuetype type;
  if (index >= call.size || napi_typeof(call.env, call.args[index], &type) != napi_ok || type != napi_string)
    throw std::invalid_argument("Expected a string");
  return to_hstring(call.string(index));
}

template<class Operation> fire_and_forget awaitSdk(HostPromise promise, Operation operation) {
  try {
    auto value = co_await operation;
    promise.finish([&] { return sdkValue(promise.env, value); });
  } catch (const hresult_error& error) {
    promise.settle(to_string(error.message()), true);
  }
}

template<class Operation> napi_value sdkPromise(napi_env env, Operation operation) {
  HostPromise promise{env};
  napi_value result;
  if (napi_create_promise(env, &promise.pending, &result) != napi_ok) return nullptr;
  awaitSdk(promise, std::move(operation));
  return result;
}

napi_value windowsSDK(const Call& call, std::string_view op, HWND window) {
  const auto env = call.env;
  napi_value result;
  napi_get_undefined(env, &result);
#include "WindowsSDK.inc"
  throw std::invalid_argument("Unknown Windows SDK call");
}

fire_and_forget openLink(HostPromise promise, std::string url) {
  try {
    const winrt::Windows::Foundation::Uri uri{to_hstring(url)};
    if (co_await winrt::Windows::System::Launcher::LaunchUriAsync(uri)) promise.settle();
    else promise.settle("Unable to open URL: " + url, true);
  } catch (const hresult_error& error) {
    promise.settle(to_string(error.message()), true);
  }
}

napi_value operate(napi_env env, napi_callback_info info) {
  if (!host || !host->surface()) {
    napi_throw_error(env, nullptr, "the One core surface is not ready");
    return nullptr;
  }
  Call call(env, info);
  uint32_t op;
  if (!call.operation(op)) return peach::napi::applyCommit(host->core(), host->surface(), call);
  if (peach::core_calls::answers(op))
    return peach::napi::callCore(env, host->core(), host->surface(), op, call.rest());
  napi_value result;
  napi_get_undefined(env, &result);
  switch (static_cast<PeachCoreOp>(op)) {
    case PeachCoreOp::createSurface: return number(env, host->surface());
    case PeachCoreOp::setDevice:
    case PeachCoreOp::destroySurface:
    case PeachCoreOp::destroy: return result;
    case PeachCoreOp::uiMeasure: return peach::napi::measure(env, host->core(), call.node(1));
    case PeachCoreOp::openDOMLink:
      openLink({env}, call.string(1));
      return result;
    case PeachCoreOp::wheelResolve:
      peach_input_wheel_resolve(host->core(), host->surface(), call.num(1), call.num(2));
      return result;
    default:
      napi_throw_error(env, nullptr, (std::string("core operation is unavailable on Windows: ") +
          peach::core_calls::name(op)).c_str());
      return nullptr;
  }
}

napi_value value(napi_env env, napi_callback_info info) {
  if (!host) {
    napi_throw_error(env, nullptr, "the core value host has closed");
    return nullptr;
  }
  return peach::napi::callValue(host->core(), Call(env, info), host->paths(), [](const auto& text, auto& path) {
    peach_vector::shapeParagraphText(host->core(), text, path);
  });
}

fire_and_forget readClipboard(HostPromise promise) {
  using namespace winrt::Windows::ApplicationModel::DataTransfer;
  try {
    const auto content = Clipboard::GetContent();
    hstring value;
    if (content && content.Contains(StandardDataFormats::Text()))
      value = co_await content.GetTextAsync();
    promise.settle(to_string(value));
  } catch (const hresult_error& error) {
    promise.settle(to_string(error.message()), true);
  }
}

napi_value hostCall(napi_env env, napi_callback_info info) {
  Call call(env, info);
  const auto op = call.string(0);
  napi_value result;
  napi_get_undefined(env, &result);
  if (!host) {
    napi_throw_error(env, nullptr, "the One window is not open");
    return nullptr;
  }
  if (const auto code = peach_op_code(op); host->surface() && peach::core_calls::answers(code))
    return peach::napi::callCore(env, host->core(), host->surface(), code, call.rest());
  const auto node = call.node(1);
  if (op == "uiMeasure") return peach::napi::measure(env, host->core(), node);
  using namespace winrt::Windows::Data::Json;
  try {
    if (op.starts_with("Windows.")) return windowsSDK(call, op, host->hwnd());
    if (op == "testSnapshot")
      return peach::napi::testSnapshot(env, host->core(), host->presented() ? host->surface() : 0);
    if (op == "testUnsettled")
      return text(env, host->presented() ? peach_core_impl::unsettled(host->core(), host->surface())
                                         : std::string("the first screen"));
    if (op == "testInput") {
      host->testInput(call.num(1), call.num(2), call.size > 3 ? std::optional{call.string(3)} : std::nullopt);
      return result;
    }
    if (op == "readClipboard" || op == "openURL") {
      HostPromise promise{env};
      if (napi_create_promise(env, &promise.pending, &result) != napi_ok) return nullptr;
      if (op == "openURL") openLink(promise, call.string(1));
      else readClipboard(promise);
      return result;
    }
    if (op == "writeClipboard") return boolean(env, writeClipboard(call.string(1)));
    if (op == "commandRole") return boolean(env, host->commandRole(call.string(1), call.num(2) != 0));
    if (op == "gestureSwitchSize") {
      const auto size = host->controls().switchSize();
      napi_value out;
      napi_create_object(env, &out);
      peach::napi::setNumber(env, out, "width", size.Width);
      peach::napi::setNumber(env, out, "height", size.Height);
      return out;
    }
    if (op == "gestureSwitch") {
      host->controls().configure(node, L"switch", JsonObject::Parse(to_hstring(call.string(2))));
    } else if (op == "activityIndicator") {
      host->controls().configure(node, L"spinner", JsonObject::Parse(to_hstring(call.string(2))));
      check(peach_leaf_invalidate(host->core(), node), "invalidate activity indicator");
    } else if (op == "textInput") {
      const auto props = JsonObject::Parse(to_hstring(call.string(2)));
      host->controls().configure(node, props.GetNamedBoolean(L"secureTextEntry", false) ? L"password" : L"text", props);
    } else if (op == "textInputCommand") {
      host->controls().command(node, call.string(2), JsonArray::Parse(to_hstring(call.string(3))));
    } else if (op == "windowsControl") {
      host->controls().configure(node, to_hstring(call.string(2)), JsonObject::Parse(to_hstring(call.string(3))));
      const auto size = host->controls().measure(node);
      return array(env, {number(env, size.Width), number(env, size.Height)});
    } else if (op == "removeWindowsControl" || op == "gestureRemoveSwitch" || op == "textInputRelease" || op == "webViewRelease") {
      host->controls().remove(node);
    } else if (op == "webView") {
      host->controls().configure(node, L"webView", JsonObject::Parse(to_hstring(call.string(2))));
    } else if (op == "webViewCommand") {
      host->controls().command(node, call.string(2), JsonArray::Parse(to_hstring(call.string(3))));
    } else if (op == "virtualView") {
      host->virtualView(node, call.num(2) != 0, int(call.num(3)));
    } else if (op == "container") {
      const auto bytes = call.array<uint8_t>(3, napi_uint8_array);
      auto reader = peach_container::Reader::open({bytes.data(), bytes.size()});
      if (!reader) throw std::invalid_argument("invalid Windows container record");
      if (const auto field = peach_container::readDomCheckable(*reader)) {
        host->controls().checkable(node, *field);
      } else if (const auto field = peach_container::readDomSelect(*reader)) {
        host->controls().select(node, *field);
      } else if (const auto iframe = peach_container::readIFrame(*reader)) {
        JsonObject source, frame;
        source.SetNamedValue(L"html", JsonValue::CreateStringValue(to_hstring(std::string(iframe->html))));
        frame.SetNamedValue(L"source", source);
        frame.SetNamedValue(L"frame", JsonValue::CreateBooleanValue(true));
        frame.SetNamedValue(L"label", JsonValue::CreateStringValue(to_hstring(std::string(iframe->title))));
        host->controls().configure(node, L"webView", frame);
      } else throw std::invalid_argument("invalid Windows container record");
    } else if (const auto status = peach::napi::scroll(host->core(), op, call)) {
      check(*status, "scroll");
    } else if (op == "resourceData") {
      const auto bytes = call.array<uint8_t>(2, napi_uint8_array);
      auto* core = host->core();
      const auto resource = call.resource(1);
      auto status = peach_core_resource_ready(core, resource, bytes.data(), bytes.size());
      if (status == PEACH_E_INVALID) status = peach_core_resource_size(core, resource, 0, 0, 0);
      if (status != PEACH_E_STALE_HANDLE) check(status, "load image resource");
    } else if (op == "colorScheme") {
      host->colorScheme(call.string(1));
    } else {
      throw std::invalid_argument("unsupported Windows host operation " + op);
    }
    return result;
  } catch (const hresult_error& error) {
    napi_throw_error(env, nullptr, to_string(error.message()).c_str());
  } catch (const std::exception& error) {
    napi_throw_error(env, nullptr, error.what());
  }
  return nullptr;
}

napi_value onEvent(napi_env env, napi_callback_info info) {
  Call call(env, info);
  napi_valuetype type;
  if (!host || call.size != 1 || napi_typeof(env, call.args[0], &type) != napi_ok || type != napi_function) {
    napi_throw_type_error(env, nullptr, "expected a Windows event listener");
    return nullptr;
  }
  host->eventListener(call.args[0]);
  napi_value result;
  napi_get_undefined(env, &result);
  return result;
}

napi_value metrics(napi_env env, napi_callback_info) {
  if (!host) {
    napi_throw_error(env, nullptr, "the One window is not open");
    return nullptr;
  }
  return peach::napi::desktopMetrics(env, host->metrics());
}

napi_value appState(napi_env env, napi_callback_info) {
  const auto state = host ? host->appState() : "background";
  napi_value result;
  napi_create_string_utf8(env, state.data(), state.size(), &result);
  return result;
}

napi_value open(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value args[2];
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  size_t length = 0;
  bool software = false;
  if (argc != 2 || napi_get_value_string_utf16(env, args[0], nullptr, 0, &length) != napi_ok ||
      napi_get_value_bool(env, args[1], &software) != napi_ok) {
    napi_throw_type_error(env, nullptr, "expected a title and software adapter flag");
    return nullptr;
  }
  if (host) {
    napi_throw_error(env, nullptr, "One window is already open");
    return nullptr;
  }
  std::u16string title(length + 1, 0);
  napi_get_value_string_utf16(env, args[0], title.data(), title.size(), &length);
  const char* stage = "activate the Windows App SDK";
  try {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto window = std::make_unique<Host>(env);
    window->open(hstring(std::wstring_view(reinterpret_cast<const wchar_t*>(title.data()), length)),
        software, stage);
    if (!window->frame(0)) throw std::runtime_error("One window closed during startup");
    host = std::move(window);
    napi_value abi;
    napi_create_uint32(env, peach_core_abi_version(), &abi);
    return abi;
  } catch (const hresult_error& error) {
    const auto message = std::string(stage) + ": " + to_string(error.message());
    napi_throw_error(env, nullptr, message.c_str());
  } catch (const std::exception& error) {
    napi_throw_error(env, nullptr, error.what());
  }
  return nullptr;
}

napi_value close(napi_env env, napi_callback_info) {
  host.reset();
  napi_value result;
  napi_get_undefined(env, &result);
  return result;
}

napi_value install(napi_env env, napi_value exports) {
  embeddedEnv = env;
  const napi_property_descriptor calls[] = {
      {"open", nullptr, open, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"operate", nullptr, operate, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"value", nullptr, value, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"metrics", nullptr, metrics, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"appState", nullptr, appState, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"call", nullptr, hostCall, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"onEvent", nullptr, onEvent, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"close", nullptr, close, nullptr, nullptr, nullptr, napi_default, nullptr},
  };
  napi_define_properties(env, exports, std::size(calls), calls);
  return exports;
}
}  // namespace

// node.lib names node.exe; Bun exports the same Node-API symbols from its executable.
extern "C" decltype(__pfnDliNotifyHook2) __pfnDliNotifyHook2 =
    [](unsigned notification, PDelayLoadInfo info) -> FARPROC {
  if (notification == dliNotePreLoadLibrary && _stricmp(info->szDll, "node.exe") == 0)
    return reinterpret_cast<FARPROC>(GetModuleHandleW(nullptr));
  return nullptr;
};

NAPI_MODULE(peach_windows, install)

extern "C" __declspec(dllexport) int peach_windows_frame(double time) {
  if (!host) return 0;
  napi_handle_scope scope;
  if (napi_open_handle_scope(embeddedEnv, &scope) != napi_ok) return -1;
  int result = -1;
  try {
    result = host->frame(time) ? 1 : 0;
    if (result) host->notifyFrame();
  } catch (const hresult_error& error) {
    std::fprintf(stderr, "%s\n", to_string(error.message()).c_str());
  } catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
  }
  napi_close_handle_scope(embeddedEnv, scope);
  return result;
}
