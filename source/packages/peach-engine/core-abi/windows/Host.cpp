#include "SystemHeaders.h"

#include <delayimp.h>
#include <node_api.h>
#include <roapi.h>
#include <shellapi.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.Graphics.h>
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

#include <Microsoft.UI.Dispatching.Interop.h>
#include <dawn/native/D3DBackend.h>
#include "../gpu/dawn_init.h"

#include "../peach_core_gpu.h"
#include "../core/bridge-commit.h"
#include "../native/NapiCoreCalls.h"
#include "../native/NapiCoreValue.h"
#include "../native/NapiDomSvg.h"
#include "../../native/core/containers/desktop_record.h"
#include "../peach_core_css.h"
#include "../peach_core_gesture.h"
#include "../peach_core_image.h"
#include "../peach_core_leaf.h"
#include "Accessibility.h"
#include "Controls.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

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

// diagnostic: every key message this thread removes from its queue, and the ones the host loop sees
bool enabled(const wchar_t* name) { return GetEnvironmentVariableW(name, nullptr, 0) != 0; }
void traceKey(const char* reader, const MSG& message) {
  if (message.message != WM_KEYDOWN && message.message != WM_CHAR) return;
  wchar_t type[64]{};
  GetClassNameW(message.hwnd, type, 64);
  std::fprintf(stderr, "KEY %s %s %x %ls\n", reader, message.message == WM_CHAR ? "char" : "down", unsigned(message.wParam), type);
  std::fflush(stderr);
}
LRESULT CALLBACK removedMessage(int code, WPARAM removed, LPARAM message) {
  if (code == HC_ACTION && removed == PM_REMOVE) traceKey("thread", *reinterpret_cast<const MSG*>(message));
  return CallNextHookEx(nullptr, code, removed, message);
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

class Host {
 public:
  explicit Host(napi_env env) : env_(env) {}
  ~Host() {
    if (events_) napi_delete_reference(env_, std::exchange(events_, nullptr));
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
    window_.Title(title);
    window_.Resize({960, 640});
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
    pointerGrid_ = xaml::Controls::Grid();
    pointerGrid_.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{}));
    panel_.Children().Append(pointerGrid_);
    xaml::Controls::Canvas menuLayer;
    panel_.Children().Append(menuLayer);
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
    peach::core_calls::attach(core_, {this, [](void* user, const peach::core_calls::Value& function,
        std::span<const peach::core_calls::Value> args, peach::core_calls::Value& result) {
      return peach::napi::invokeHeld(static_cast<Host*>(user)->env_, function, args, result);
    }});
    peach_css_set_dom_capabilities(core_, PEACH_DOM_OPENS_LINKS | PEACH_DOM_NATIVE_CHECKBOX);
    // a leaf (a web view) takes its css size; without a measurer it lays out as empty text
    const peach_leaf_measurer leaves{nullptr, [](void*, peach_node, double width, peach_measure_mode widthMode,
        double height, peach_measure_mode heightMode, double* measuredWidth, double* measuredHeight) {
      *measuredWidth = widthMode == PEACH_MEASURE_EXACTLY ? width : 0;
      *measuredHeight = heightMode == PEACH_MEASURE_EXACTLY ? height : 0;
      return PEACH_OK;
    }};
    check(peach_core_set_leaf_measurer(core_, &leaves), "install the leaf measurer");
    controls_.attach(compositor_, island_, root_, menuLayer, renderLink_, [this](peach_node node, std::string_view name, const auto& props) {
      emit(node, name, to_string(props.Stringify()));
    });
    check(peach_focus_set_native_handler(core_, [](void* user, peach_node node, uint32_t focused) {
      static_cast<Host*>(user)->controls_.focus(node, focused != 0);
    }, this), "install native control focus");
    installPointer();
    keyboard_ = input::InputKeyboardSource::GetForIsland(island_);
    keyboard_.KeyDown([this](auto const&, auto const& args) { key(PEACH_KEY_DOWN, args); });
    keyboard_.KeyUp([this](auto const&, auto const& args) { key(PEACH_KEY_UP, args); });
    bridgeHwnd_ = winrt::Microsoft::UI::GetWindowFromWindowId(bridge_.WindowId());
    accessibility_.attach(core_, bridgeHwnd_, island_, controls_);
    bridge_.Show();
    window_.Show();
  }

  bool frame(double time) {
    time_ = time;
    MSG message;
    static const bool trace = enabled(L"ONE_KEY_TRACE"), filter = enabled(L"ONE_KEY_FILTER");
    static const auto hook = trace ? SetWindowsHookExW(WH_GETMESSAGE, removedMessage, nullptr, GetCurrentThreadId()) : nullptr;
    (void)hook;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      if (message.message == WM_QUIT) return false;
      if (trace) traceKey("loop", message);
      if (filter && ContentPreTranslateMessage(&message)) continue;
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    if (closing_ || closed_) return false;
    instance_.ProcessEvents();
    if (presentation_->failed) throw std::runtime_error("Windows presentation queue failed");
    if (presentation_->waiting) return true;
    RECT rect{};
    GetClientRect(bridgeHwnd_, &rect);
    const auto width = static_cast<uint32_t>(rect.right - rect.left);
    const auto height = static_cast<uint32_t>(rect.bottom - rect.top);
    const auto scale = std::max(1.0f, island_.RasterizationScale());
    if (!width || !height || IsIconic(winrt::Microsoft::UI::GetWindowFromWindowId(window_.Id()))) return true;
    const bool resized = width_ != width || height_ != height || scale_ != scale;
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
      metrics_.width = logicalWidth;
      metrics_.height = logicalHeight;
      metrics_.scale = scale;
      if (!surface_) {
        check(peach_surface_create(core_, &metrics_, &surface_), "create surface");
        check(peach_gpu_attach(core_, surface_, device_.Get(), WGPUTextureFormat_BGRA8Unorm), "attach Graphite");
        peach_txn* txn;
        check(peach_txn_begin(core_, surface_, &txn), "begin root");
        peach_node node;
        check(peach_txn_create(txn, PEACH_NODE_BOX, &node), "create root");
        check(peach_surface_set_root(core_, surface_, node), "set root");
        check(peach_txn_commit(txn), "commit root");
      } else {
        check(peach_surface_set_device(core_, surface_, &metrics_), "resize surface");
      }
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
    controls_.layout(core_, surface_, scale_);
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

  const peach_device& metrics() const { return metrics_; }
  void colorScheme(std::string_view scheme) {
    metrics_.dark = scheme == "dark";
    // the next frame hands the changed device to the surface
    width_ = 0;
  }
  peach_core* core() const { return core_; }
  peach_surface surface() const { return surface_; }
  double now() const { return time_; }
  std::string_view appState() const {
    const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(window_.Id());
    if (IsIconic(hwnd)) return "background";
    return GetAncestor(GetForegroundWindow(), GA_ROOTOWNER) == hwnd ? "active" : "inactive";
  }
  void eventListener(napi_value callback) {
    if (events_) napi_delete_reference(env_, std::exchange(events_, nullptr));
    napi_create_reference(env_, callback, 1, &events_);
  }
  peach::windows_host::Controls& controls() { return controls_; }
  peach_vector::PathCommands& paths() { return paths_; }

 private:
  struct Presentation {
    bool waiting = false;
    bool failed = false;
  };
  static constexpr auto usages = wgpu::TextureUsage::RenderAttachment |
      wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc;

  void emit(peach_node node, std::string_view name, std::string_view data);

  void key(peach_key_phase phase, const input::KeyEventArgs& args) {
    if (!surface_) return;
    const auto virtualKey = unsigned(args.VirtualKey());
    std::string_view key;
    std::string_view code;
    switch (virtualKey) {
      case VK_TAB: key = code = "Tab"; break;
      case VK_ESCAPE: key = code = "Escape"; break;
      case VK_RETURN: key = code = "Enter"; break;
      case VK_SPACE: key = " "; code = "Space"; break;
      case VK_LEFT: key = code = "ArrowLeft"; break;
      case VK_RIGHT: key = code = "ArrowRight"; break;
      case VK_UP: key = code = "ArrowUp"; break;
      case VK_DOWN: key = code = "ArrowDown"; break;
      default: return;
    }
    const uint32_t modifiers = (GetKeyState(VK_SHIFT) < 0 ? PEACH_KEY_SHIFT : 0) |
        (GetKeyState(VK_CONTROL) < 0 ? PEACH_KEY_CONTROL : 0) |
        (GetKeyState(VK_MENU) < 0 ? PEACH_KEY_ALT : 0);
    peach_key_event event{phase, modifiers, 0, 0, key.data(), key.size(), code.data(), code.size(), time_};
    uint32_t handled = 0;
    peach_input_key(core_, surface_, &event, &handled);
    args.Handled(handled != 0);
  }

  void pointer(peach_pointer_phase phase, const xaml::Input::PointerRoutedEventArgs& args) {
    if (!surface_) return;
    const auto point = args.GetCurrentPoint(pointerGrid_);
    const auto id = point.PointerId();
    const auto p = point.Position();
    if (phase == PEACH_POINTER_DOWN) {
      if (!point.Properties().IsLeftButtonPressed()) return;
      pointers_.insert(id);
      pointerGrid_.CapturePointer(args.Pointer());
    } else if (!pointers_.contains(id)) {
      if (phase == PEACH_POINTER_MOVE)
        peach_input_hover(core_, surface_, PEACH_HOVER_MOVE, id, p.X, p.Y, time_);
      return;
    } else if (phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL) {
      pointers_.erase(id);
    }
    peach_input_pointer(core_, surface_, phase, id, p.X, p.Y, time_);
    args.Handled(true);
  }

  void installPointer() {
    pointerGrid_.PointerPressed([this](auto const&, auto const& args) { pointer(PEACH_POINTER_DOWN, args); });
    pointerGrid_.PointerMoved([this](auto const&, auto const& args) { pointer(PEACH_POINTER_MOVE, args); });
    pointerGrid_.PointerReleased([this](auto const&, auto const& args) { pointer(PEACH_POINTER_UP, args); });
    pointerGrid_.PointerCanceled([this](auto const&, auto const& args) { pointer(PEACH_POINTER_CANCEL, args); });
    pointerGrid_.PointerCaptureLost([this](auto const&, auto const& args) { pointer(PEACH_POINTER_CANCEL, args); });
    pointerGrid_.PointerWheelChanged([this](auto const&, const xaml::Input::PointerRoutedEventArgs& args) {
      if (!surface_) return;
      const auto point = args.GetCurrentPoint(pointerGrid_);
      const auto p = point.Position();
      const double delta = -point.Properties().MouseWheelDelta();
      const bool horizontal = point.Properties().IsHorizontalMouseWheel();
      uint32_t held = 0;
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
  HWND bridgeHwnd_ = nullptr;
  wgpu::Instance instance_;
  wgpu::Device device_;
  wgpu::Surface swapchain_;
  std::shared_ptr<Presentation> presentation_ = std::make_shared<Presentation>();
  napi_env env_;
  napi_ref events_ = nullptr;
  peach_core* core_ = nullptr;
  peach_surface surface_ = 0;
  peach_device metrics_{};
  std::unordered_set<uint32_t> pointers_;
  peach::windows_host::Controls controls_;
  peach::windows_host::Accessibility accessibility_;
  peach_vector::PathCommands paths_;
  double time_ = 0;
  uint32_t width_ = 0, height_ = 0;
  float scale_ = 0;
  bool closing_ = false, closed_ = false, presented_ = false;
};

thread_local std::unique_ptr<Host> host;
thread_local napi_env embeddedEnv = nullptr;

napi_value number(napi_env env, double input) {
  napi_value value;
  napi_create_double(env, input, &value);
  return value;
}

napi_value boolean(napi_env env, bool input) {
  napi_value value;
  napi_get_boolean(env, input, &value);
  return value;
}

napi_value text(napi_env env, std::string_view input) {
  napi_value value;
  napi_create_string_utf8(env, input.data(), input.size(), &value);
  return value;
}

napi_value array(napi_env env, std::initializer_list<napi_value> values) {
  napi_value result;
  napi_create_array_with_length(env, values.size(), &result);
  uint32_t index = 0;
  for (auto value : values) napi_set_element(env, result, index++, value);
  return result;
}

struct Call {
  napi_env env;
  size_t size = 9;
  napi_value args[9]{};

  Call(napi_env env, napi_callback_info info) : env(env) {
    napi_get_cb_info(env, info, &size, args, nullptr, nullptr);
  }

  double num(size_t index) const {
    double value = 0;
    if (index < size) napi_get_value_double(env, args[index], &value);
    return value;
  }

  std::string string(size_t index) const {
    size_t length = 0;
    if (index >= size || napi_get_value_string_utf8(env, args[index], nullptr, 0, &length) != napi_ok) return {};
    std::string result(length + 1, '\0');
    napi_get_value_string_utf8(env, args[index], result.data(), result.size(), &length);
    result.resize(length);
    return result;
  }

  std::span<const napi_value> rest() const { return {args + 1, size ? size - 1 : 0}; }

  template<class T> std::span<T> array(size_t index, napi_typedarray_type expected) const {
    napi_typedarray_type type;
    void* data = nullptr;
    size_t length = 0;
    if (index >= size || napi_get_typedarray_info(env, args[index], &type, &length, &data, nullptr, nullptr) != napi_ok || type != expected)
      return {};
    return {static_cast<T*>(data), length};
  }
};

void Host::emit(peach_node node, std::string_view name, std::string_view data) {
  if (!events_) return;
  napi_value callback, receiver;
  napi_get_reference_value(env_, events_, &callback);
  napi_get_undefined(env_, &receiver);
  const napi_value args[] = {text(env_, std::to_string(node)), text(env_, name), text(env_, data)};
  napi_call_function(env_, receiver, callback, std::size(args), args, nullptr);
}

napi_value apply(napi_env env, napi_callback_info info) {
  Call call(env, info);
  const auto commands = call.array<uint32_t>(0, napi_uint32_array);
  const auto payload = call.array<uint8_t>(1, napi_uint8_array);
  if (!host || !host->surface() || !commands.data()) {
    napi_throw_type_error(env, nullptr, "expected a live window and commit buffers");
    return nullptr;
  }
  std::vector<uint32_t> result;
  const auto status = peach::applyBridgeCommit(host->core(), host->surface(), commands.data(), commands.size(),
      payload.data(), payload.size(), result, false);
  if (status != PEACH_OK) {
    char reason[256]{};
    peach_core_last_error(host->core(), reason, std::size(reason));
    napi_throw_error(env, nullptr, ("One commit failed: " + std::to_string(status) + " " + reason).c_str());
    return nullptr;
  }
  napi_value value, buffer;
  void* data = nullptr;
  const auto bytes = result.size() * sizeof(uint32_t);
  napi_create_arraybuffer(env, bytes, &data, &buffer);
  if (bytes) std::memcpy(data, result.data(), bytes);
  napi_create_typedarray(env, napi_uint32_array, result.size(), buffer, 0, &value);
  return value;
}

napi_value operate(napi_env env, napi_callback_info info) {
  if (!host || !host->surface()) {
    napi_throw_error(env, nullptr, "the One core surface is not ready");
    return nullptr;
  }
  Call call(env, info);
  const auto op = uint32_t(call.num(0));
  if (peach::core_calls::answers(op))
    return peach::napi::callCore(env, host->core(), host->surface(), op, call.rest());
  napi_value result;
  napi_get_undefined(env, &result);
  switch (static_cast<PeachCoreOp>(op)) {
    case PeachCoreOp::createSurface: return number(env, host->surface());
    case PeachCoreOp::setDevice:
    case PeachCoreOp::destroySurface:
    case PeachCoreOp::destroy: return result;
    case PeachCoreOp::openDOMLink:
      ShellExecuteW(nullptr, L"open", to_hstring(call.string(1)).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
  const Call call(env, info);
  const auto op = call.string(0);
  if (const auto result = peach::napiMotionValue(env, op, call)) return *result;
  if (const auto result = peach::napiDomSvg(env, op, call, host->paths())) return *result;
  return peach::napiCoreValue(env, host->core(), op, {call.args, call.size});
}

napi_value hostCall(napi_env env, napi_callback_info info) {
  Call call(env, info);
  const auto op = call.string(0);
  napi_value result;
  napi_get_undefined(env, &result);
  if (op == "requestFrame") return result;
  if (!host) {
    napi_throw_error(env, nullptr, "the One window is not open");
    return nullptr;
  }
  if (const auto code = peach_op_code(op); host->surface() && peach::core_calls::answers(code))
    return peach::napi::callCore(env, host->core(), host->surface(), code, call.rest());
  const auto node = static_cast<peach_node>(call.num(1));
  using namespace winrt::Windows::Data::Json;
  try {
    if (op == "textInput") {
      const auto props = JsonObject::Parse(to_hstring(call.string(2)));
      host->controls().configure(node, props.GetNamedBoolean(L"secureTextEntry", false) ? L"password" : L"text", props);
    } else if (op == "textInputCommand") {
      host->controls().command(node, call.string(2), JsonArray::Parse(to_hstring(call.string(3))));
    } else if (op == "windowsControl") {
      host->controls().configure(node, to_hstring(call.string(2)), JsonObject::Parse(to_hstring(call.string(3))));
      const auto size = host->controls().measure(node);
      return array(env, {number(env, size.Width), number(env, size.Height)});
    } else if (op == "removeWindowsControl" || op == "webViewRelease") {
      host->controls().remove(node);
    } else if (op == "webView") {
      host->controls().configure(node, L"webView", JsonObject::Parse(to_hstring(call.string(2))));
    } else if (op == "webViewCommand") {
      host->controls().command(node, call.string(2), JsonArray::Parse(to_hstring(call.string(3))));
    } else if (op == "container") {
      const auto bytes = call.array<uint8_t>(3, napi_uint8_array);
      auto reader = peach_container::Reader::open({bytes.data(), bytes.size()});
      const auto iframe = reader ? peach_container::readIFrame(*reader) : std::nullopt;
      if (!iframe) throw std::invalid_argument("invalid Windows container record");
      JsonObject source, frame;
      source.SetNamedValue(L"html", JsonValue::CreateStringValue(to_hstring(std::string(iframe->html))));
      frame.SetNamedValue(L"source", source);
      frame.SetNamedValue(L"frame", JsonValue::CreateBooleanValue(true));
      frame.SetNamedValue(L"label", JsonValue::CreateStringValue(to_hstring(std::string(iframe->title))));
      host->controls().configure(node, L"webView", frame);
    } else if (op == "animateScroll") {
      check(peach_core_animate_scroll(host->core(), node, call.num(2), call.num(3)), "animate scroll");
    } else if (op == "scrollTo" || op == "scrollToEnd") {
      double offset[] = {call.num(2), call.num(3)};
      bool animated = call.num(4);
      if (op == "scrollToEnd") {
        double extent[2];
        if (!peach_node_content_size(host->core(), node, extent)) return result;
        const bool horizontal = call.num(3);
        offset[0] = horizontal ? extent[0] : 0;
        offset[1] = horizontal ? 0 : extent[1];
        animated = call.num(2);
      }
      const auto status = animated ? peach_core_animate_scroll(host->core(), node, offset[0], offset[1])
                                   : peach_core_scroll_to(host->core(), node, offset[0], offset[1], 0);
      check(status, "scroll");
    } else if (op == "resourceData") {
      const auto bytes = call.array<uint8_t>(2, napi_uint8_array);
      auto* core = host->core();
      auto status = peach_core_resource_ready(core, node, bytes.data(), bytes.size());
      if (status == PEACH_E_INVALID) status = peach_core_resource_size(core, node, 0, 0, 0);
      if (status != PEACH_E_STALE_HANDLE) check(status, "load image resource");
    } else if (op == "colorScheme") {
      host->colorScheme(call.string(1));
    } else if (op == "openURL") {
      const auto url = to_hstring(call.string(1));
      ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
  const auto& metrics = host->metrics();
  return array(env, {number(env, metrics.width), number(env, metrics.height), number(env, metrics.scale), boolean(env, metrics.dark)});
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
      {"apply", nullptr, apply, nullptr, nullptr, nullptr, napi_default, nullptr},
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
extern "C" const PfnDliHook __pfnDliNotifyHook2 = [](unsigned notification, PDelayLoadInfo info) -> FARPROC {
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
  } catch (const hresult_error& error) {
    std::fprintf(stderr, "%s\n", to_string(error.message()).c_str());
  } catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
  }
  napi_close_handle_scope(embeddedEnv, scope);
  return result;
}
