#include "../core/bridge-records.h"
#include "../core/bridge-commit.h"
#include "../core/core.h"
#include "../core/PeachCoreOp.h"
#include "../input/host_scroll.h"
#include "../markdown/markdown-jsc.h"
#include "../native/JscCoreCalls.h"
#include "../native/JscEventObjects.h"
#include "../native/JscResponder.h"
#include "../native/PeachFrames.h"
#include "../native/PeachHostLoop.h"
#include "../native/PeachScheduler.h"
#include "../peach_core_accessibility.h"
#include "../peach_core_closure.h"
#include "../peach_core_css.h"
#include "../peach_core_dom_text.h"
#include "../input/node_geometry_values.h"
#include "../peach_core_focus.h"
#include "../peach_core_image.h"
#include "../peach_core_keyboard.h"
#include "../peach_core_layers.h"
#include "../mount/stream.h"
#include "../peach_core_list.h"
#include "../peach_core_mount.h"
#include "../peach_core_vector.h"
#include "../value/jsc.h"
#include "../value/values.h"
#include "../world/image-jsc.h"
#include "../world/jsc.h"
#include "../world/libraries.h"
#include "../world/player.h"
#include "../../native/core/containers/container_record.h"
#include "../../native/core/containers/keyboard_record.h"
#include "../../native/core/containers/media_record.h"
#include "../../native/core/input/touch_action.h"
#include "../../native/core/list/plan_value.h"
#include "../../native/core/peach_core_scroll.h"
#include "../../native/core/style/color_parse.h"
#include "../../native/scene_table.h"
#include "../closure/android-text.h"
#include "../paint/svg_images.h"
#include "../gpu/gpu_surface.h"
#include "PeachGPU.h"
extern "C" void peach_paint_set_constrained_memory(int constrained);
#include "PeachJava.h"
#include <android/asset_manager_jni.h>
#include <android/hardware_buffer_jni.h>
#include <charconv>
#include "PeachText.h"
#include "peach_core_closure_fields.h"
#include "../native/BunContext.h"
#include "../native/JscDOMSelector.h"
#include "../native/JscDOMText.h"
#include "../../native/core/host_now.h"
#include "../../native/core/utf.h"
#include "../../native/text/sf_pro_metrics.h"
#include "../gpu/webgpu_host_jsc.h"
#ifdef PEACH_ANDROID_DRAWING
#include "PeachDrawing.h"
#endif
#include "PeachNitro.h"
#ifdef PEACH_ANDROID_SQLITE
#include "PeachSQLite.h"
#endif

#include <android/api-level.h>
#include <android/bitmap.h>
#include <android/data_space.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <link.h>
#include <malloc.h>
#include <time.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

extern "C" int bun_embed_poll_fd();
extern "C" void bun_embed_collect_idle();
extern "C" void bun_embed_collect_full();

namespace {
namespace host = peach::host;
using peach_values_jsc::string;
using peach_values_jsc::text;

const peach_android_nitro* nitroHooks = nullptr;

double now(void*) {
  timespec time{};
  clock_gettime(CLOCK_MONOTONIC, &time);
  return double(time.tv_sec) * 1000 + double(time.tv_nsec) / 1e6;
}

JSValueRef startWorldRenderer(JSContextRef context, JSObjectRef, JSObjectRef, size_t count, const JSValueRef args[],
    JSValueRef* exception);
bool nextFrame(double* nowSec, double* targetSec, double* intervalSec);

void defineGlobal(JSContextRef context, const char* name, JSObjectRef value) {
  const auto key = JSStringCreateWithUTF8CString(name);
  JSObjectSetProperty(context, JSContextGetGlobalObject(context), key, value,
      kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete, nullptr);
  JSStringRelease(key);
}

void logLines(int priority, const std::string& message) {
  for (size_t start = 0; start < message.size();) {
    const auto end = message.find('\n', start);
    __android_log_write(priority, "One", message.substr(start, end - start).c_str());
    if (end == std::string::npos) break;
    start = end + 1;
  }
}

JSValueRef get(JSContextRef context, JSObjectRef object, const char* name) {
  const auto key = JSStringCreateWithUTF8CString(name);
  const auto value = JSObjectGetProperty(context, object, key, nullptr);
  JSStringRelease(key);
  return value;
}

void set(JSContextRef context, JSObjectRef object, const char* name, JSValueRef value) {
  const auto key = JSStringCreateWithUTF8CString(name);
  JSObjectSetProperty(context, object, key, value, kJSPropertyAttributeNone, nullptr);
  JSStringRelease(key);
}

jstring javaString(JNIEnv* env, JSContextRef context, JSValueRef value, JSValueRef* error) {
  const auto source = JSValueToStringCopy(context, value, error);
  if (!source) return nullptr;
  const auto result = env->NewString(JSStringGetCharactersPtr(source), JSStringGetLength(source));
  JSStringRelease(source);
  return result;
}

jbyteArray javaBytes(JNIEnv* env, std::span<const uint8_t> bytes) {
  if (bytes.size() > INT32_MAX) return nullptr;
  const auto size = static_cast<jsize>(bytes.size());
  const auto result = env->NewByteArray(size);
  if (result && size)
    env->SetByteArrayRegion(result, 0, size, reinterpret_cast<const jbyte*>(bytes.data()));
  return result;
}

JSValueRef jsString(JNIEnv* env, JSContextRef context, jstring value) {
  if (!value) return JSValueMakeNull(context);
  const auto chars = env->GetStringChars(value, nullptr);
  if (!chars) return JSValueMakeUndefined(context);
  const auto source = JSStringCreateWithCharacters(chars, env->GetStringLength(value));
  env->ReleaseStringChars(value, chars);
  const auto result = JSValueMakeString(context, source);
  JSStringRelease(source);
  return result;
}

JSValueRef jsJson(JNIEnv* env, JSContextRef context, jstring value) {
  if (!value) return nullptr;
  const auto source = JSValueToStringCopy(context, jsString(env, context, value), nullptr);
  if (!source) return nullptr;
  const auto result = JSValueMakeFromJSONString(context, source);
  JSStringRelease(source);
  return result;
}

struct Record {
  JSContextRef context;
  JSObjectRef object;

  JSValueRef at(const char* key) const {
    return object ? get(context, object, key) : JSValueMakeUndefined(context);
  }

  double number(const char* key, double fallback = 0) const {
    const auto value = at(key);
    return JSValueIsNumber(context, value) ? JSValueToNumber(context, value, nullptr) : fallback;
  }

  Record child(const char* key) const {
    const auto value = at(key);
    return {context, JSValueIsObject(context, value) ? JSValueToObject(context, value, nullptr) : nullptr};
  }

  uint32_t integer(const char* key) const { return static_cast<uint32_t>(number(key)); }
};

constexpr std::array safeAreaFields{
    "top", "right", "bottom", "left", "x", "y", "width", "height"};
constexpr std::array safeAreaEventFields{
    "insetTop", "insetRight", "insetBottom", "insetLeft",
    "frameX", "frameY", "frameWidth", "frameHeight"};

struct SafeArea {
  std::array<double, safeAreaFields.size()> metrics{};
  std::array<peach_value, safeAreaFields.size()> values{};
  bool attached = false;
  bool notifyAttachment = false;
  bool notify = false;
  bool sent = false;
};

struct VirtualView {
  int mode;
  int renderState;
};

struct ScrollOptions {
  jint flags;
  double decelerationRate;
  double snapInterval;
  std::vector<double> snapOffsets;
};

struct Measurement {
  peach_node node;
  JSObjectRef callback;
};

struct Runtime {
  std::mutex hostTaskMutex;
  std::vector<std::function<void()>> hostTasks;
  JavaVM* vm = nullptr;
  JSObjectRef gpuAPI = nullptr;
  JNIEnv* env = nullptr;
  jobject activity = nullptr;
  jobject assets = nullptr;
  // the process's PeachHost: services, storage and the runtime timer answer there,
  // with or without an activity
  jobject host = nullptr;
  // started by a background job, before any activity attached a window
  bool headless = false;
  jmethodID scheduleDisplay = nullptr, publish = nullptr, loadImage = nullptr;
  jmethodID stepFrameScroll = nullptr, finishDisplayFrame = nullptr;
  jmethodID platformAttachments = nullptr;
  jmethodID pagerPageOffset = nullptr;
  jmethodID configureGPU = nullptr;
  jmethodID isShaderVisible = nullptr;
  jmethodID frameQueued = nullptr;
  jmethodID scheduleShaders = nullptr;
  jmethodID captureSkinRipple = nullptr;
  jmethodID captureElement = nullptr;
  std::unordered_map<int, JSObjectRef> elementCaptures;
  int nextElementCapture = 1;
  jmethodID scheduleRuntimeTimer = nullptr;
  int taskPollFd = -1;
  jmethodID measureWindow = nullptr, scheduleMeasurements = nullptr;
  jmethodID requestImage = nullptr, abortImageRequest = nullptr, isImageCached = nullptr, prefetchImage = nullptr;
  jmethodID callNativeSource = nullptr;
#ifdef PEACH_ANDROID_DRAWING
  std::unique_ptr<peach::android::Drawing> drawing;
  jmethodID configureDrawing = nullptr, invalidateDrawing = nullptr;
#endif
  jmethodID initialURL = nullptr, handleIntent = nullptr, setBackEnabled = nullptr, defaultBack = nullptr, commandRole = nullptr;
  jmethodID setCommandKeysEnabled = nullptr;
  jmethodID copySelection = nullptr;
  jmethodID materialColor = nullptr, showSystemButton = nullptr;
  jmethodID appInfo = nullptr, androidStorage = nullptr;
  jmethodID speechCapability = nullptr, motionAvailability = nullptr, serviceSync = nullptr;
  jmethodID localAuthenticationStatus = nullptr, authenticateLocally = nullptr;
  jmethodID passkeysAvailable = nullptr, performPasskey = nullptr;
  jmethodID notificationsCommand = nullptr, requestNotificationPermission = nullptr;
  jmethodID notificationsPushEnabled = nullptr;
  jmethodID showAlert = nullptr, showShare = nullptr, openFile = nullptr;
  jmethodID showAndroidMenu = nullptr, configureMenuTrigger = nullptr;
  jmethodID androidHapticFeedback = nullptr;
  jmethodID androidKeyboardFocus = nullptr;
  jmethodID virtualKeyboardVisibility = nullptr;
  jmethodID configureInput = nullptr, commandInput = nullptr, releaseInput = nullptr;
  jmethodID configureDateInput = nullptr;
  jmethodID configureRangeInput = nullptr;
  jmethodID configureCheckable = nullptr;
  jmethodID configureSelect = nullptr;
  jmethodID configureKeyboardGesture = nullptr;
  jmethodID configureScroll = nullptr, commandScroll = nullptr;
  jmethodID gestureScrollFind = nullptr, gestureScrollOffset = nullptr;
  jmethodID gestureScrollHold = nullptr, gestureScrollRelease = nullptr;
  jmethodID configureRefresh = nullptr, configureProgress = nullptr, configureTabs = nullptr;
  jmethodID switchSize = nullptr, configureSwitch = nullptr;
  jmethodID configureScrollMarker = nullptr, configureReservedRegions = nullptr;
  jmethodID configureSheet = nullptr, configureStack = nullptr;
  jmethodID configureDOMPresentation = nullptr;
  jmethodID configureTooltip = nullptr, configureSwipeRow = nullptr;
  jmethodID configureToolbar = nullptr, configureCompose = nullptr, configureEffect = nullptr;
  jmethodID configureKotlinSource = nullptr;
  jmethodID configurePager = nullptr, commandPager = nullptr;
  jmethodID configureCamera = nullptr, cameraCommand = nullptr, showShaderEffect = nullptr, applyCameraZoom = nullptr;
  jmethodID configureVideo = nullptr, configureMap = nullptr;
  jmethodID configureViewFeedback = nullptr, updateViewHotspot = nullptr, setViewPressed = nullptr;
  jmethodID configureWebView = nullptr, commandWebView = nullptr;
  jmethodID statusBar = nullptr, embeddedAssetURL = nullptr, accessibilityInfo = nullptr;
  jmethodID isFontLoaded = nullptr;
  jmethodID launchScreen = nullptr;
  jmethodID scheduleIdleTrim = nullptr;
  JSGlobalContextRef context = nullptr;
  void* nitro = nullptr;
#ifdef PEACH_ANDROID_SQLITE
  jmethodID sqlitePaths = nullptr;
#endif
  std::unique_ptr<host::Loop, decltype(&host::loopDestroy)> loop{nullptr, host::loopDestroy};
  bool scrolling = false;
  JSObjectRef backCallback = nullptr, linkCallback = nullptr;
  JSObjectRef commandKeyCallback = nullptr;
  JSObjectRef focusCallback = nullptr;
  bool focusRan = false;
  JSObjectRef keyboardListener = nullptr;
  JSObjectRef localAuthenticationCallback = nullptr;
  JSObjectRef passkeyResolve = nullptr, passkeyReject = nullptr;
  JSObjectRef notificationListener = nullptr;
  float settledKeyboardHeight = 0;
  std::vector<Measurement> pendingMeasurements, mountedMeasurements;
  std::map<jint, JSObjectRef> alerts;
  jint nextAlert = 0;
  peach_core* core = nullptr;
  std::unique_ptr<peach::markdown::HostMarkdown> markdownHost;
  peach_txn* transaction = nullptr;
  peach_surface surface = 0;
  peach_device device{};
  double windowHeight = 0;
  double measuredHeight = 0;
  double layoutKeyboardHeight = 0;
  double keyboardProgress = 0;
  bool keyboardOverlaysContent = false;
  double fontScale = 1;
  bool appActive = false;
  bool windowFocused = false;
  bool reducedMotion = false;
  bool highContrast = false;
  bool plainSurface = false;
  std::map<peach_node, SafeArea> safeAreas;
  std::map<peach_node, VirtualView> virtualViews;
  std::set<peach_node> keyboardControllers;
  std::map<peach_node, ScrollOptions> scrollOptions;
  struct CommitChanges {
    std::map<peach_node, ScrollOptions> scroll;
    std::vector<peach_node> released;

    void clear() { scroll.clear(); released.clear(); }
  } pendingCommitChanges;
  std::vector<jlong> retiredMounts;
  // per node host calls (containers, inputs, switches, stacks) and status bar settings live in
  // the activity's views, so an activity that replaces a destroyed one receives them again
  std::map<std::pair<peach_node, std::string>, std::vector<JSValueRef>> configurations;
  std::optional<bool> statusBarHidden, statusBarDarkContent;
  // the visible stack screen's statusBarHidden, which wins over the app's own while it is set
  std::optional<bool> routeStatusBarHidden;
  bool preparingDrawn = false;
  uint32_t framesSinceIdleTrim = 0;
  uint32_t retiredSinceIdleTrim = 0;
  wgpu::Device readyDrawnDevice;
  // the surface whose layers were read last
  peach_surface layersSurface = 0;
  peach_surface drawnSurface = 0;
  uint64_t drawnRevision = 0;
  std::vector<peach_layer_peer> drawnChanges;
  // join the shader worker before destroying the host task queue.
  peach::android::GPU gpu{[this](peach_node node) {
    env->CallVoidMethod(activity, frameQueued, static_cast<jlong>(node));
  }};
  struct CameraZoom { peach_value value; double applied = NAN; };
  std::unordered_map<peach_node, CameraZoom> cameraZooms;
  // each button element and the peach_system_button its view last showed
  std::unordered_map<peach_node, uint32_t> systemButtons;
  uint64_t systemButtonGeneration = 0;
  // each one/game world's frame, drawn on the page's device and copied into its canvas
  std::unordered_map<peach_node, wgpu::Texture> worldTargets;

  // the label colors of android's material button, light then dark
  static inline std::array<std::array<uint32_t, 2>, 2> buttonText{};
  uint32_t paletteRevision = 0;

  void readMaterialText() {
    const auto previous = buttonText;
    constexpr const char* roles[]{"onSecondaryContainer", "onSurface"};
    for (size_t role = 0; role < 2; ++role)
      for (const bool dark : {false, true}) {
        const auto name = env->NewStringUTF(roles[role]);
        const auto color = static_cast<jstring>(env->CallObjectMethod(activity, materialColor, name,
            jboolean(true), jboolean(dark)));
        env->DeleteLocalRef(name);
        if (!color) continue;
        const char* text = env->GetStringUTFChars(color, nullptr);
        buttonText[role][dark] = uint32_t(std::strtoul(text + 1, nullptr, 16));
        env->ReleaseStringUTFChars(color, text);
        env->DeleteLocalRef(color);
      }
    if (buttonText != previous) ++paletteRevision;
  }

  // the revision sits above the trait bits, so styles resolved from an older palette resolve again
  void publishMaterialColors() {
    peach_css_platform_colors(core, materialText,
        (highContrast ? PEACH_CSS_COLOR_HIGH_CONTRAST : 0) | paletteRevision << 8);
  }

  static uint32_t materialText(const char* name, size_t size, uint32_t dark, uint32_t, double rgba[4]) {
    const std::string_view keyword(name, size);
    const bool disabled = keyword == "-android-disabled-text";
    if (!disabled && keyword != "-android-button-text") return 0;
    const uint32_t color = buttonText[disabled][dark != 0];
    for (int i = 0; i < 3; ++i) rgba[i] = ((color >> (16 - 8 * i)) & 255) / 255.0;
    rgba[3] = disabled ? 0.38 : 1;
    return 1;
  }

  void prepareDrawn() {
    if (preparingDrawn) return;
    preparingDrawn = true;
    gpu.prepareDrawn([this](wgpu::Device device) {
      postHostTask([this, device = std::move(device)] {
        readyDrawnDevice = device;
      });
    });
  }

  void attachDrawn() {
    if (drawnSurface != surface) {
      if (!readyDrawnDevice || !gpu.attachDrawn(core, surface, readyDrawnDevice, vm)) return;
      drawnSurface = surface;
      drawnRevision = 0;
    }
  }

  // reads the layers of a page with a scroller: what is too far out of sight to need a view, and what
  // the drawn surface shows. answers how often the latter changed, and 0 while there is no such surface
  uint64_t projectLayers() {
    const peach_core_impl::SurfaceScope scope(core, surface);
    if (!scope) return 0;
    const bool drawn = drawnSurface == surface, first = layersSurface != surface;
    if (first && !drawn && !peach_core_impl::layersScroll(core)) return 0;
    layersSurface = surface;
    peach_core_impl::layersSetDrawn(core, drawn);
    const uint64_t revision = drawn ? drawnRevision : 0;
    auto platform = static_cast<jlongArray>(
        env->CallObjectMethod(activity, platformAttachments, static_cast<jboolean>(first)));
    if (env->ExceptionCheck()) return 0;
    if (!platform && !peach_core_impl::layersPending(core)) return revision;
    if (platform) {
      const auto length = env->GetArrayLength(platform);
      std::vector<jlong> values(length);
      if (length) env->GetLongArrayRegion(platform, 0, length, values.data());
      env->DeleteLocalRef(platform);
      if (env->ExceptionCheck() || values.empty()) return 0;
      peach_core_impl::layersSetAccessibilityClient(core, surface, values[0] != 0);
      std::vector<peach_node> attachments;
      attachments.reserve(values.size() - 1);
      for (size_t index = 1; index < values.size(); ++index) {
        const auto node = static_cast<peach_node>(values[index]);
        if (peach_core_impl::surfaceSlot(core, node) >= 0) attachments.push_back(node);
      }
      std::sort(attachments.begin(), attachments.end());
      peach_core_impl::layersSetPlatformAttachments(core, attachments);
    }
    drawnChanges.clear();
    const auto status = peach_layers_read(core, surface, nullptr,
        &drawnChanges, [](void* owner, const peach_layer_peer* peers, size_t count) {
          auto& changes = *static_cast<std::vector<peach_layer_peer>*>(owner);
          changes.assign(peers, peers + count);
        });
    if (status != PEACH_OK || !drawn) return 0;
    for (const auto& peer : drawnChanges) gpu.bindDrawn(core, surface, peer.node, peer.draws_content);
    if (!drawnChanges.empty() || !drawnRevision) ++drawnRevision;
    return drawnRevision;
  }

  void postHostTask(std::function<void()> task) {
    {
      const std::lock_guard lock(hostTaskMutex);
      hostTasks.push_back(std::move(task));
    }
    requestFrame(host::kFrameExternal);
  }

  void runHostTasks() {
    std::vector<std::function<void()>> tasks;
    {
      const std::lock_guard lock(hostTaskMutex);
      tasks.swap(hostTasks);
    }
    for (const auto& task : tasks) task();
  }

  void scheduleDisplayOnUI(double delay) {
    const std::lock_guard lock(hostTaskMutex);
    if (!activity) return;
    JNIEnv* thread = nullptr;
    const auto state = vm->GetEnv(reinterpret_cast<void**>(&thread), JNI_VERSION_1_6);
    if (state != JNI_OK && vm->AttachCurrentThread(&thread, nullptr) != JNI_OK) return;
    thread->CallVoidMethod(activity, scheduleDisplay, delay);
    if (state == JNI_EDETACHED) vm->DetachCurrentThread();
  }

  void requestFrame(host::FrameReason reason) {
    if (loop) host::loopRequestFrame(loop.get(), reason);
  }

  void runRuntimeTasks() {
    const auto paint = core ? core->paintGen : 0;
    host::loopRuntimeTurn(loop.get());
    if (core && surface) {
      // what this turn committed is laid out here, so the next frame only shows it
      if (const peach_core_impl::SurfaceScope scope(core, surface); scope) peach_core_impl::settleLayout(core);
      double next = NAN;
      peach_mount_next_frame(core, surface, now(nullptr), &next);
      if (!std::isnan(next) || core->paintGen != paint) requestFrame(host::kFramePaint);
    }
  }

  void sampleValues() {
    if (core && peach_value_take_changed(core, 1)) invoke("peachSampleValues", 0, nullptr);
  }

  host::FrameResult mountFrame(double time);

  bool registerRuntimeTasks() {
    if (taskPollFd >= 0) return true;
    auto* looper = ALooper_forThread();
    if (!looper) return false;
    const int fd = bun_embed_poll_fd();
    if (fd < 0 || ALooper_addFd(looper, fd, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT,
        [](int, int, void* data) {
          auto& runtime = *static_cast<Runtime*>(data);
          runtime.runRuntimeTasks();
          return 1;
        }, this) != 1) return false;
    taskPollFd = fd;
    return true;
  }

  JSObjectRef nativeGPU() {
    if (gpuAPI) return gpuAPI;
    const auto& instance = gpu.instance();
    if (!instance) return nullptr;
    gpuAPI = PeachWebGPUInstallHost(context, instance.Get(), [this](PeachWebGPUTask task) {
      postHostTask(std::move(task));
    }, [this](WGPUDevice device) {
      gpu.releaseDevice(device);
    });
    JSValueProtect(context, gpuAPI);
    return gpuAPI;
  }

#ifdef PEACH_ANDROID_DRAWING
  void mountDrawing(peach_node node, bool attach) {
    if (activity) env->CallVoidMethod(activity, configureDrawing,
        static_cast<jlong>(node), static_cast<jboolean>(attach));
  }
#endif

  void publishScrollOptions(peach_node node, const ScrollOptions* options) {
    if (!activity) return;
    jdoubleArray offsets = nullptr;
    if (options) {
      offsets = env->NewDoubleArray(options->snapOffsets.size());
      if (!options->snapOffsets.empty())
        env->SetDoubleArrayRegion(offsets, 0, options->snapOffsets.size(), options->snapOffsets.data());
    }
    env->CallVoidMethod(activity, configureScroll, static_cast<jlong>(node),
        options ? options->flags : jint{0}, options ? options->decelerationRate : 0.,
        options ? options->snapInterval : 0., offsets);
    if (offsets) env->DeleteLocalRef(offsets);
  }

  static void stageScrollOptions(void* target, peach_node node, const peach_scroll_props& props) {
    auto& changes = *static_cast<CommitChanges*>(target);
    const double rate = props.deceleration == PEACH_DECELERATION_RATE
        ? props.deceleration_rate : props.deceleration == PEACH_DECELERATION_FAST ? .9 : .985;
    std::vector<double> offsets;
    if (props.snap_offset_count)
      offsets.assign(props.snap_offsets, props.snap_offsets + props.snap_offset_count);
    changes.scroll[node] = ScrollOptions{static_cast<jint>(props.flags), rate, props.snap_interval, std::move(offsets)};
  }

  static void stageNodeRelease(void* target, peach_node node) {
    auto& changes = *static_cast<CommitChanges*>(target);
    changes.scroll.erase(node);
    changes.released.push_back(node);
  }

  void applyStatusBar() {
    if (!activity) return;
    if (const auto hidden = routeStatusBarHidden ? routeStatusBarHidden : statusBarHidden)
      env->CallVoidMethod(activity, statusBar, JNI_TRUE, static_cast<jboolean>(*hidden));
    if (statusBarDarkContent)
      env->CallVoidMethod(activity, statusBar, JNI_FALSE, static_cast<jboolean>(*statusBarDarkContent));
  }

  bool replayConfigurations() {
    if (!context) return true;
    peach::JscApiLock lock(context);
    const auto retained = configurations;
    for (const auto& [key, configuration] : retained) {
      JSValueRef error = nullptr;
      call(configuration.size(), configuration.data(), &error);
      if (error || env->ExceptionCheck()) return false;
    }
    return true;
  }

  void publishCommitChanges(CommitChanges& changes) {
    for (auto node : changes.released) {
      if (scrollOptions.erase(node)) publishScrollOptions(node, nullptr);
      for (auto entry = configurations.lower_bound({node, ""});
           entry != configurations.end() && entry->first.first == node;) {
        for (const auto value : entry->second) JSValueUnprotect(context, value);
        entry = configurations.erase(entry);
      }
      retiredMounts.push_back(static_cast<jlong>(node));
    }
    for (auto& [node, options] : changes.scroll) {
      publishScrollOptions(node, &options);
      scrollOptions.insert_or_assign(node, std::move(options));
    }
    changes.clear();
  }

  JSValueRef number(double value) { return JSValueMakeNumber(context, value); }

  JSObjectRef rect(peach_rect frame) {
    const auto value = JSObjectMake(context, nullptr, nullptr);
    set(context, value, "x", number(frame.x));
    set(context, value, "y", number(frame.y));
    set(context, value, "width", number(frame.width));
    set(context, value, "height", number(frame.height));
    return value;
  }

  JSObjectRef viewport() {
    const auto size = rect({0, 0, device.width, device.height});
    set(context, size, "scale", number(device.scale));
    return size;
  }

  bool geometry(peach_node target, peach_rect& frame, double& pageX, double& pageY) {
    peach_mount_node item{};
    if (peach_layers_node(core, peach_layers_id(target), &item) != PEACH_OK || item.node != target)
      return false;
    frame = item.frame;
    pageX = frame.x;
    pageY = frame.y;
    while (item.parent) {
      const auto parent = item.parent;
      if (peach_layers_node(core, peach_layers_id(parent), &item) != PEACH_OK || item.node != parent)
        return false;
      pageX += item.frame.x - item.scroll_x;
      pageY += item.frame.y - item.scroll_y;
    }
    return true;
  }

  JSValueRef geometry(peach_node target) {
    peach_rect frame{};
    double pageX, pageY;
    if (!geometry(target, frame, pageX, pageY)) return JSValueMakeNull(context);
    const auto result = rect(frame);
    set(context, result, "pageX", number(pageX));
    set(context, result, "pageY", number(pageY));
    return result;
  }

  JSValueRef mountedGeometry(peach_node target) {
    peach_mount_node item{};
    if (peach_layers_node(core, peach_layers_id(target), &item) != PEACH_OK || item.node != target)
      return JSValueMakeNull(context);
    const auto bounds = static_cast<jdoubleArray>(
        env->CallObjectMethod(activity, measureWindow, static_cast<jlong>(target)));
    jdouble window[4];
    if (bounds) {
      env->GetDoubleArrayRegion(bounds, 0, 4, window);
      env->DeleteLocalRef(bounds);
    } else {
      if (env->ExceptionCheck()) return JSValueMakeNull(context);
      const peach_core_impl::SurfaceScope scope(core, surface);
      if (!scope || (!peach_core_impl::layersDrawsNode(core, target) &&
          !peach_core_impl::layersOutOfSight(core, peach_core_impl::slotOf(core, target))))
        return JSValueMakeNull(context);
      peach_rect drawn{};
      if (peach_node_bounding_client_rect(core, target, &drawn) != PEACH_OK)
        return JSValueMakeNull(context);
      const auto origin = static_cast<jdoubleArray>(
          env->CallObjectMethod(activity, measureWindow, static_cast<jlong>(PEACH_NODE_NONE)));
      if (!origin) return JSValueMakeNull(context);
      env->GetDoubleArrayRegion(origin, 0, 2, window);
      env->DeleteLocalRef(origin);
      window[0] += drawn.x;
      window[1] += drawn.y;
      window[2] = drawn.width;
      window[3] = drawn.height;
    }
    const auto result = rect({item.frame.x, item.frame.y, window[2], window[3]});
    set(context, result, "pageX", number(window[0]));
    set(context, result, "pageY", number(window[1]));
    return result;
  }

  SafeArea& safeArea(peach_node node) {
    auto [entry, created] = safeAreas.try_emplace(node);
    auto& area = entry->second;
    if (created) {
      area.metrics = {device.safe_top, device.safe_right, device.safe_bottom, device.safe_left,
                        0, 0, device.width, device.height};
    }
    return area;
  }

  void updateSafeAreas() {
    bool dirty = false;
    for (auto entry = safeAreas.begin(); entry != safeAreas.end();) {
      auto& [node, area] = *entry;
      peach_rect frame{};
      double x, y;
      if (!geometry(node, frame, x, y)) {
        if (peach_node_frame(core, node, &frame) == PEACH_E_STALE_HANDLE) {
          for (auto value : area.values) if (value) peach_value_release(core, value);
          entry = safeAreas.erase(entry);
        } else {
          ++entry;
        }
        continue;
      }
      ++entry;
      if (!area.attached && area.notifyAttachment) {
        area.attached = true;
        const auto event = JSObjectMake(context, nullptr, nullptr);
        set(context, event, "attached", JSValueMakeBoolean(context, true));
        const JSValueRef args[] = {text(context, std::to_string(node)), event};
        invoke("peachSafeAreaChanged", 2, args);
      }
      const std::array next{
          std::clamp(device.safe_top - y, 0., frame.height),
          std::clamp(x + frame.width - (device.width - device.safe_right), 0., frame.width),
          std::clamp(y + frame.height - (device.height - device.safe_bottom), 0., frame.height),
          std::clamp(device.safe_left - x, 0., frame.width),
          frame.x, frame.y, frame.width, frame.height,
      };
      if (area.sent && next == area.metrics) continue;
      for (size_t i = 0; i < next.size(); i++) {
        if (!area.values[i] || next[i] == area.metrics[i]) continue;
        const peach_value_data data{PEACH_VALUE_NUMBER, {next[i]}, nullptr, 0};
        peach_value_set(core, area.values[i], &data);
        dirty = true;
      }
      area.metrics = next;
      area.sent = true;
      if (area.notify) {
        const auto event = JSObjectMake(context, nullptr, nullptr);
        for (size_t i = 0; i < next.size(); i++)
          set(context, event, safeAreaEventFields[i], number(next[i]));
        const JSValueRef args[] = {text(context, std::to_string(node)), event};
        invoke("peachSafeAreaChanged", 2, args);
      }
    }
    if (dirty) peach_value_flush(core);
  }

  void updateVirtualViews() {
    std::vector<std::pair<peach_node, peach_virtual_view_record>> changes;
    for (auto entry = virtualViews.begin(); entry != virtualViews.end();) {
      auto& [node, view] = *entry;
      peach_virtual_view_record record{};
      const auto status = peach_mount_virtual_view(core, node, &record);
      if (status == PEACH_E_STALE_HANDLE) {
        entry = virtualViews.erase(entry);
        continue;
      }
      ++entry;
      if (status != PEACH_OK || record.mode == view.mode) continue;
      const int previous = view.mode;
      view.mode = record.mode;
      if (record.mode == 0 && previous == 1 && view.renderState == 1) continue;
      changes.emplace_back(node, record);
    }
    for (const auto& [node, record] : changes) {
      const auto event = JSObjectMake(context, nullptr, nullptr);
      set(context, event, "mode", number(record.mode));
      set(context, event, "targetRect", rect(record.target));
      set(context, event, "thresholdRect", rect(record.threshold));
      const JSValueRef args[] = {text(context, std::to_string(node)), event};
      invoke("peachVirtualViewEvent", 2, args);
    }
  }

  JSObjectRef cornerRadii() {
    const JSValueRef radii[] = {number(device.corner_radii[0]), number(device.corner_radii[1]),
                               number(device.corner_radii[2]), number(device.corner_radii[3])};
    return JSObjectMakeArray(context, 4, radii, nullptr);
  }

  JSObjectRef metrics() {
    const auto value = JSObjectMake(context, nullptr, nullptr);
    set(context, value, "window", viewport());
    const auto screen = viewport();
    set(context, screen, "height", number(windowHeight));
    set(context, value, "screen", screen);
    set(context, value, "fontScale", number(fontScale));
    set(context, value, "dark", JSValueMakeBoolean(context, device.dark));
    set(context, value, "cornerRadii", cornerRadii());
    set(context, value, "reducedMotion", JSValueMakeBoolean(context, reducedMotion));
    set(context, value, "highContrast", JSValueMakeBoolean(context, highContrast));
    const auto insets = JSObjectMake(context, nullptr, nullptr);
    set(context, insets, "top", number(device.safe_top));
    set(context, insets, "right", number(device.safe_right));
    set(context, insets, "bottom", number(device.safe_bottom));
    set(context, insets, "left", number(device.safe_left));
    set(context, value, "safeArea", insets);
    return value;
  }

  JSValueRef invoke(const char* name, size_t count, const JSValueRef* args) {
    const auto value = get(context, JSContextGetGlobalObject(context), name);
    if (!JSValueIsObject(context, value)) return nullptr;
    const auto callback = JSValueToObject(context, value, nullptr);
    return JSObjectIsFunction(context, callback) ? invoke(callback, count, args) : nullptr;
  }

  double viewportHeight() const {
    return keyboardOverlaysContent ? windowHeight :
        std::min(measuredHeight, std::max(1., windowHeight - layoutKeyboardHeight));
  }

  void publishDevice() {
    if (surface) peach_surface_set_device(core, surface, &device);
    const JSValueRef next = metrics();
    invoke("peachDeviceMetricsChanged", 1, &next);
  }

  void resizeKeyboardViewport() {
    const auto height = viewportHeight();
    if (device.height == height) return;
    device.height = height;
    publishDevice();
  }

  std::array<JSValueRef, 4> virtualKeyboardRect() {
    const auto& frame = core->keyboard;
    return {number(frame[0]), number(frame[1]), number(frame[2]), number(frame[3])};
  }

  bool updateKeyboardFrame(double height, double progress) {
    keyboardProgress = progress;
    height = std::min(height, windowHeight);
    const peach_rect frame{0, windowHeight - height, device.width, height};
    const auto previous = core->keyboard;
    peach_keyboard_update(core, &frame, progress);
    if (!keyboardOverlaysContent || core->keyboard == previous) return false;
    const auto next = virtualKeyboardRect();
    return invoke("peachVirtualKeyboardGeometry", next.size(), next.data()) != nullptr;
  }

  void containerEvent(peach_node node, JSValueRef name, JSValueRef payload) {
    const JSValueRef args[] = {
      number(static_cast<uint32_t>(node)), number(static_cast<uint32_t>(node >> 32)),
      name, payload,
    };
    invoke("peachContainerEvent", 4, args);
  }

  void deviceEvent(const char* name, JSValueRef value) {
    const JSValueRef items[] = {text(context, name), value};
    const JSValueRef args[] = {
      text(context, "RCTDeviceEventEmitter"),
      text(context, "emit"),
      JSObjectMakeArray(context, 2, items, nullptr),
    };
    invoke("__peachCallJSModule", 3, args);
    host::loopRuntimeTurn(loop.get());
  }

  void appState(bool active) {
    if (appActive == active) return;
    appActive = active;
    // delivered at once: a paused activity gets no frames to drain it
    if (core && peach_core_app_state(core, active ? PEACH_APP_ACTIVE : PEACH_APP_BACKGROUND, now(nullptr)) == PEACH_OK)
      invoke("peachAndroidDispatchEvents", 0, nullptr);
    if (!context) return;
    const auto value = JSObjectMake(context, nullptr, nullptr);
    set(context, value, "app_state", text(context, appActive ? "active" : "background"));
    deviceEvent("appStateDidChange", value);
  }

  void appFocus(bool focused) {
    if (windowFocused == focused) return;
    windowFocused = focused;
    if (context) deviceEvent("appStateFocusChange", JSValueMakeBoolean(context, focused));
  }

  bool notifyKeyboard(int phase, float height, double duration) {
    if (phase == 1) return false;
    const auto previous = settledKeyboardHeight;
    const bool ending = phase == 2;
    if (ending) settledKeyboardHeight = height;
    if (!keyboardListener || height == previous) return false;
    peach::JscApiLock lock(context);
    const auto coordinates = [&](float inset) {
      const auto frame = JSObjectMake(context, nullptr, nullptr);
      set(context, frame, "screenX", number(0));
      set(context, frame, "screenY", number(windowHeight - inset));
      set(context, frame, "width", number(device.width));
      set(context, frame, "height", number(inset));
      return frame;
    };
    const auto event = JSObjectMake(context, nullptr, nullptr);
    set(context, event, "startCoordinates", coordinates(previous));
    set(context, event, "endCoordinates", coordinates(height));
    set(context, event, "duration", number(std::max(0.0, duration)));
    set(context, event, "easing", text(context, "keyboard"));
    set(context, event, "isEventFromThisApp", JSValueMakeBoolean(context, true));
    const auto emit = [&](const char* name) {
      const JSValueRef args[] = {text(context, name), event};
      invoke(keyboardListener, 2, args);
    };
    emit(ending ? "keyboardDidChangeFrame" : "keyboardWillChangeFrame");
    if (previous == 0) emit(ending ? "keyboardDidShow" : "keyboardWillShow");
    else if (height == 0) emit(ending ? "keyboardDidHide" : "keyboardWillHide");
    return true;
  }

  JSValueRef invoke(JSObjectRef callback, size_t count, const JSValueRef* args) {
    if (!callback) return nullptr;
    JSValueRef error = nullptr;
    const auto result = JSObjectCallAsFunction(context, callback, nullptr, count, args, &error);
    if (error) reportException(error);
    return result;
  }

  void finishLocalAuthentication(bool success, JSValueRef code, JSValueRef message) {
    const auto callback = std::exchange(localAuthenticationCallback, nullptr);
    if (!callback) return;
    const JSValueRef args[] = {JSValueMakeBoolean(context, success), code, message};
    invoke(callback, 3, args);
    JSValueUnprotect(context, callback);
    host::loopRuntimeTurn(loop.get());
  }

  void finishPasskey(JSValueRef credential, JSValueRef failure) {
    const auto resolve = std::exchange(passkeyResolve, nullptr);
    const auto reject = std::exchange(passkeyReject, nullptr);
    if (!resolve) return;
    if (JSValueIsNull(context, failure)) invoke(resolve, 1, &credential);
    else {
      const JSValueRef error = JSObjectMakeError(context, 1, &failure, nullptr);
      invoke(reject, 1, &error);
    }
    JSValueUnprotect(context, resolve);
    JSValueUnprotect(context, reject);
  }

  bool focusCall(const char* name, std::initializer_list<JSValueRef> arguments) {
    if (!focusCallback) return false;
    focusRan = true;
    std::vector<JSValueRef> values{text(context, name)};
    values.insert(values.end(), arguments);
    const auto result = invoke(focusCallback, values.size(), values.data());
    return result && JSValueToBoolean(context, result);
  }

  JSValueRef focusHandle(peach_node handle) { return text(context, std::to_string(handle)); }

  uint32_t focusKey(peach_node target, const peach_key_event& key) {
    const auto event = JSObjectMake(context, nullptr, nullptr);
    set(context, event, "type", text(context, key.phase == PEACH_KEY_DOWN ? "keydown" : "keyup"));
    set(context, event, "key", text(context, std::string(key.key, key.key_len)));
    set(context, event, "code", text(context, std::string(key.code, key.code_len)));
    set(context, event, "shiftKey", JSValueMakeBoolean(context, key.modifiers & PEACH_KEY_SHIFT));
    set(context, event, "ctrlKey", JSValueMakeBoolean(context, key.modifiers & PEACH_KEY_CONTROL));
    set(context, event, "altKey", JSValueMakeBoolean(context, key.modifiers & PEACH_KEY_ALT));
    set(context, event, "metaKey", JSValueMakeBoolean(context, key.modifiers & PEACH_KEY_META));
    set(context, event, "repeat", JSValueMakeBoolean(context, key.repeat));
    set(context, event, "isComposing", JSValueMakeBoolean(context, key.composing));
    return focusCall("key", {focusHandle(target), event});
  }

  peach_status setFocusClient(JSValueRef value, JSValueRef* error) {
    if (!replaceCallback(focusCallback, value, error)) return PEACH_E_INVALID;
    const peach_focus_client client{
      this,
      +[](void* user, const peach_focus_change* change) {
        auto& self = *static_cast<Runtime*>(user);
        self.focusCall("focus", {self.focusHandle(change->previous), self.focusHandle(change->next),
            JSValueMakeBoolean(self.context, change->visible)});
      },
      +[](void* user, peach_node target, const peach_key_event* event) {
        return static_cast<Runtime*>(user)->focusKey(target, *event);
      },
      +[](void* user, peach_node target) {
        auto& self = *static_cast<Runtime*>(user);
        self.focusCall("activate", {self.focusHandle(target)});
      },
      +[](void* user, peach_node target) {
        auto& self = *static_cast<Runtime*>(user);
        self.focusCall("close", {self.focusHandle(target)});
      },
      +[](void* user, peach_node target, uint32_t before, peach_dom_edit_kind kind,
          const uint16_t* data, size_t length) -> uint32_t {
        auto& self = *static_cast<Runtime*>(user);
        JSValueRef value = JSValueMakeNull(self.context);
        if (data) {
          const auto string = JSStringCreateWithCharacters(data, length);
          value = JSValueMakeString(self.context, string);
          JSStringRelease(string);
        }
        return self.focusCall("text", {self.focusHandle(target),
            JSValueMakeBoolean(self.context, before), self.number(kind), value});
      },
      +[](void* user, const char* bytes, size_t length) {
        auto& self = *static_cast<Runtime*>(user);
        const auto text = peach::utf16(std::string_view(bytes, length));
        const auto value = self.env->NewString(reinterpret_cast<const jchar*>(text.data()), text.size());
        self.env->CallVoidMethod(self.activity, self.copySelection, value);
        self.env->DeleteLocalRef(value);
      },
    };
    return peach_focus_set_client(core, focusCallback ? &client : nullptr);
  }

  void reportException(JSValueRef error) {
    // the window's error listeners hear it first, as in a browser; one that cancels it keeps it out of logcat
    const auto global = JSContextGetGlobalObject(context);
    const auto report = get(context, global, "__oneReportError");
    if (JSValueIsObject(context, report)) {
      const auto function = JSValueToObject(context, report, nullptr);
      JSValueRef thrown = nullptr;
      if (function && JSObjectIsFunction(context, function)) {
        const auto handled = JSObjectCallAsFunction(context, function, global, 1, &error, &thrown);
        if (!thrown && handled && JSValueToBoolean(context, handled)) return;
      }
    }
    logLines(ANDROID_LOG_ERROR, string(context, error));
    if (!JSValueIsObject(context, error)) return;
    const auto stack = get(context, JSValueToObject(context, error, nullptr), "stack");
    if (JSValueIsString(context, stack)) logLines(ANDROID_LOG_ERROR, string(context, stack));
  }

  bool replaceCallback(JSObjectRef& slot, JSValueRef value, JSValueRef* error) {
    JSObjectRef callback = nullptr;
    if (!JSValueIsNull(context, value)) {
      if (!JSValueIsObject(context, value)) return false;
      callback = JSValueToObject(context, value, error);
      if (!callback || !JSObjectIsFunction(context, callback)) return false;
      JSValueProtect(context, callback);
    }
    if (slot) JSValueUnprotect(context, slot);
    slot = callback;
    return true;
  }

  peach_node recognizerNode(peach_recognizer handle) const {
    if (!core || !handle) return 0;
    const size_t count = peach_core_recognizers(core, nullptr, 0);
    if (!count) return 0;
    std::vector<peach_recognizer_info> infos(count);
    peach_core_recognizers(core, infos.data(), count);
    for (const auto& info : infos)
      if (info.recognizer == handle) return info.node;
    return 0;
  }

  JSValueRef call(size_t count, const JSValueRef* args, JSValueRef* error);

  JSValueRef gestureFields(JSObjectRef value, const peach_gesture_event& gesture) {
    peach_world_hit hit;
    const auto entity = peach_world_pick(core, surface, gesture.surface_x, gesture.surface_y, &hit) == PEACH_OK
        ? number(hit.entity) : JSValueMakeNull(context);
    return peach::jsc::gestureEventFields(context, value, gesture, entity);
  }

  void compatibilityGesture(const peach_gesture_event& gesture, double time) {
    const auto value = JSObjectMake(context, nullptr, nullptr);
    set(context, value, "type", number(PEACH_EVENT_GESTURE));
    set(context, value, "surface", number(surface));
    set(context, value, "timeMs", number(time - timeOriginMs()));
    const JSValueRef args[] = {gestureFields(value, gesture), value};
    invoke("peachGestureEvent", 2, args);
  }

  double timeOriginMs() const { return loop ? host::loopTimeOriginMs(loop.get()) : 0; }

  JSObjectRef drainEvents() {
    return peach::jsc::drainEventObjects(context, core,
        [this](peach_rect frame) { return rect(frame); },
        [this](JSObjectRef value, const peach_gesture_event& gesture) { gestureFields(value, gesture); },
        timeOriginMs());
  }

  void gesturePointers(peach_recognizer recognizer, peach_pointer_phase phase,
      const peach_gesture_pointer* points, size_t count, bool contentTouch) {
    const auto values = JSObjectMakeArray(context, 0, nullptr, nullptr);
    for (size_t i = 0; i < count; ++i) {
      const auto& point = points[i];
      const auto object = JSObjectMake(context, nullptr, nullptr);
      set(context, object, "pointer", number(point.pointer));
      set(context, object, "stationary", JSValueMakeBoolean(context, point.stationary != 0));
      set(context, object, "x", number(point.x));
      set(context, object, "y", number(point.y));
      set(context, object, "surfaceX", number(point.surface_x));
      set(context, object, "surfaceY", number(point.surface_y));
      JSObjectSetPropertyAtIndex(context, values, i, object, nullptr);
    }
    const JSValueRef args[] = {text(context, std::to_string(recognizer)), number(phase), values,
      JSValueMakeBoolean(context, contentTouch)};
    invoke("peachGesturePointer", 4, args);
  }

  // the metrics the app's root reads as it creates its surface
  void publishDeviceGlobal() {
    const auto state = viewport();
    set(context, state, "personality", number(device.personality));
    set(context, state, "safeTop", number(device.safe_top));
    set(context, state, "safeRight", number(device.safe_right));
    set(context, state, "safeBottom", number(device.safe_bottom));
    set(context, state, "safeLeft", number(device.safe_left));
    set(context, state, "dark", JSValueMakeBoolean(context, device.dark));
    set(context, state, "cornerRadii", cornerRadii());
    set(context, JSContextGetGlobalObject(context), "peachDevice", state);
  }

  bool start(bool hasHingeSensor, float hingeAngle) {
    static const char* const argv[] = {"one", nullptr};
    context = peach::createBunContext(1, argv);
    if (!context) {
      __android_log_write(ANDROID_LOG_ERROR, "One", "Bun could not open the app's embedded program");
      return false;
    }
    peach::frames::install();
    host::LoopHost loopHost;
    loopHost.user = this;
    loopHost.displayNowMs = [] { return now(nullptr); };
    // react renders in turns that end before the display's next frame, as on ios
    loopHost.schedulerSliceMs = 2;
    loopHost.schedulerFrameClock = nextFrame;
    loopHost.armFrame = [](void* user, double delay) {
      static_cast<Runtime*>(user)->scheduleDisplayOnUI(delay);
    };
    loopHost.scheduleRuntime = [](void* user, double delay) {
      auto& runtime = *static_cast<Runtime*>(user);
      runtime.env->CallVoidMethod(runtime.host, runtime.scheduleRuntimeTimer, delay);
    };
    loopHost.turn = [](void* user, double) {
      auto& runtime = *static_cast<Runtime*>(user);
      runtime.scrolling = runtime.activity &&
          runtime.env->CallBooleanMethod(runtime.activity, runtime.stepFrameScroll) == JNI_TRUE;
      runtime.runHostTasks();
      if (runtime.core && runtime.surface) runtime.attachDrawn();
      runtime.sampleValues();
      if (peach_core_pending_events(runtime.core)) return true;
      if (!runtime.core || !runtime.surface) return false;
      const peach_core_impl::SurfaceScope scope(runtime.core, runtime.surface);
      return scope && runtime.core->active->commitLayoutPending;
    };
    loopHost.frame = [](void* user, double time) {
      return static_cast<Runtime*>(user)->mountFrame(time);
    };
    loopHost.report = [](void* user, JSValueRef exception) {
      static_cast<Runtime*>(user)->reportException(exception);
    };
    if (nitroHooks) {
      nitro = nitroHooks->install(context, this, [](void* user) {
        static_cast<Runtime*>(user)->requestFrame(host::kFrameCommit);
      }, [](void* user, bool hold, bool fade) {
        auto& self = *static_cast<Runtime*>(user);
        if (self.activity) self.env->CallVoidMethod(self.activity, self.launchScreen,
            static_cast<jboolean>(hold), static_cast<jboolean>(fade));
      }, device.width, device.height, hasHingeSensor, hingeAngle);
      if (!nitro) return false;
    }
    // react's JSI installers assume any nativeRuntimeScheduler is their own host object.
    loop.reset(host::loopCreate(context, loopHost));
    peach_host_services services{};
    services.user = this;
    services.now_ms = now;
    services.motion_ms = [](void* user, double time) {
      return host::loopMotionTime(static_cast<Runtime*>(user)->loop.get(), time);
    };
    services.request_frame = [](void* user, peach_surface) {
      auto& runtime = *static_cast<Runtime*>(user);
      runtime.requestFrame(host::kFramePaint);
    };
    services.load_resource = [](void* user, peach_resource resource, const char* url, size_t length) {
      auto& runtime = *static_cast<Runtime*>(user);
      if (!runtime.activity) return;
      const auto description = runtime.env->NewStringUTF(std::string(url, length).c_str());
      runtime.env->CallVoidMethod(runtime.activity, runtime.loadImage, resource, description);
      runtime.env->DeleteLocalRef(description);
    };
    if (peach_core_create(&services, &core) != PEACH_OK) return false;
    peach_paint_set_constrained_memory(1);
    peach_core_impl::painterUseAndroidFonts(core);
    peach_css_set_reduced_motion(core, reducedMotion);
    publishMaterialColors();
    const peach_gesture_host gestures{this,
      [](void* user, peach_recognizer, const peach_gesture_event* gesture, double time,
          uint32_t compatibility) {
        if (compatibility) static_cast<Runtime*>(user)->compatibilityGesture(*gesture, time);
        return 1;
      },
      [](void* user, peach_recognizer recognizer, peach_pointer_phase phase,
          const peach_gesture_pointer* points, size_t count, double, uint32_t contentTouch) {
        static_cast<Runtime*>(user)->gesturePointers(recognizer, phase, points, count, contentTouch != 0);
      }};
    if (peach_core_set_gesture_host(core, &gestures) != PEACH_OK) return false;
    // a headless start installs text when the first activity attaches
    if (activity && peachAndroidTextInstall(core, env, activity) != PEACH_OK) return false;
    const auto global = JSContextGetGlobalObject(context);
    publishDeviceGlobal();
    if (headless) set(context, global, "peachHeadless", JSValueMakeBoolean(context, true));
    const auto proxy = JSObjectMake(context, nullptr, nullptr);
    set(context, global, "nativeModuleProxy", proxy);
    {
      JSClassDefinition fontDef = kJSClassDefinitionEmpty;
      fontDef.callAsFunction = [](JSContextRef ctx, JSObjectRef, JSObjectRef,
                                  size_t count, const JSValueRef* args, JSValueRef* error) -> JSValueRef {
        auto fail = [&](const char* message) -> JSValueRef {
          if (error) {
            const auto msg = text(ctx, message);
            *error = JSObjectMakeError(ctx, 1, &msg, nullptr);
          }
          return JSValueMakeUndefined(ctx);
        };
        if (count != 5) return fail("font measurement requires five arguments");
        const auto code = JSValueToNumber(ctx, args[0], error);
        if (error && *error) return JSValueMakeUndefined(ctx);
        using peach_text::sf::Metric;
        if (!std::isfinite(code) || std::trunc(code) != code || code < 0 || code > int(Metric::Weight))
          return fail("unknown font measurement");
        const auto op = static_cast<Metric>(static_cast<int>(code));
        const auto input = JSValueToNumber(ctx, args[1], error);
        if (error && *error) return JSValueMakeUndefined(ctx);
        const auto weight = JSValueToNumber(ctx, args[2], error);
        if (error && *error) return JSValueMakeUndefined(ctx);
        const bool hasName = !JSValueIsNull(ctx, args[3]) && !JSValueIsUndefined(ctx, args[3]);
        std::string name;
        if (hasName) name = string(ctx, args[3]);
        peach_text::FontCurve curve;
        if (!JSValueIsNull(ctx, args[4]) && !JSValueIsUndefined(ctx, args[4])) {
          const auto points = JSValueToObject(ctx, args[4], error);
          if (!points || (error && *error)) return fail("invalid font metric curve");
          const auto lenKey = JSStringCreateWithUTF8CString("length");
          const auto lenVal = JSObjectGetProperty(ctx, points, lenKey, error);
          JSStringRelease(lenKey);
          const auto length = static_cast<size_t>(JSValueToNumber(ctx, lenVal, error));
          if ((error && *error) || !length || length % 2) return fail("invalid font metric curve");
          curve.reserve(length / 2);
          for (size_t i = 0; i < length; i += 2) {
            const auto x = JSValueToNumber(ctx, JSObjectGetPropertyAtIndex(ctx, points, unsigned(i), error), error);
            const auto y = JSValueToNumber(ctx, JSObjectGetPropertyAtIndex(ctx, points, unsigned(i + 1), error), error);
            if (error && *error) return JSValueMakeUndefined(ctx);
            curve.push_back({x, y});
          }
        } else if (op == Metric::TrackingUnits || op == Metric::CurveTracking) {
          return fail("missing font metric curve");
        }
        return JSValueMakeNumber(
            ctx,
            peach_text::sf::metric(op, input, weight, hasName ? &name : nullptr,
                                   curve.empty() ? nullptr : &curve));
      };
      const auto fontClass = JSClassCreate(&fontDef);
      const auto fontMetrics = JSObjectMake(context, nullptr, nullptr);
      set(context, fontMetrics, "measure", JSObjectMake(context, fontClass, nullptr));
      JSClassRelease(fontClass);
      set(context, proxy, "PeachFontMetrics", fontMetrics);
    }
#ifdef PEACH_ANDROID_SQLITE
    const auto directories = static_cast<jobjectArray>(env->CallObjectMethod(host, sqlitePaths));
    if (!directories) return false;
    std::array<std::string, 3> paths;
    for (size_t i = 0; i < paths.size(); i++) {
      const auto path = static_cast<jstring>(env->GetObjectArrayElement(directories, i));
      if (!path) continue;
      paths[i] = string(context, jsString(env, context, path));
      env->DeleteLocalRef(path);
    }
    env->DeleteLocalRef(directories);
    try {
      peach::installAndroidSQLite(*static_cast<facebook::jsi::Runtime*>(nitro), std::move(paths));
    } catch (const std::exception& error) {
      __android_log_write(ANDROID_LOG_ERROR, "One", error.what());
      return false;
    }
#endif
    JSClassDefinition definition = kJSClassDefinitionEmpty;
    definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef,
                                   size_t count, const JSValueRef* args, JSValueRef* error) {
      peach::JscApiLock lock(context);
      return static_cast<Runtime*>(JSObjectGetPrivate(function))->call(count, args, error);
    };
    const auto klass = JSClassCreate(&definition);
    set(context, global, "__peachCall", JSObjectMake(context, klass, this));
    JSClassRelease(klass);
    peach::java::install(env, {
      context, vm, this,
      [](void* user) { return static_cast<Runtime*>(user)->activity; },
      [](void* user, JSValueRef error) { static_cast<Runtime*>(user)->reportException(error); },
      [](void* user) { host::loopRuntimeTurn(static_cast<Runtime*>(user)->loop.get()); },
    });
    peachInstallValues(context, core, peachAndroidVectorText);
    peach::world::jsc::install(context, core);
    defineGlobal(context, "__peachStartWorldRenderer", JSObjectMakeFunctionWithCallback(context, nullptr, startWorldRenderer));
    defineGlobal(context, "__peachDecodeWorldImage",
        JSObjectMakeFunctionWithCallback(context, nullptr, peach::world::jsc::decodeImage));
    static constexpr peach::world::libraries::Library physics{"libOnePhysics.so", "one_game_create_physics",
        "__peachCreatePhysics", "one/game/physics could not load libOnePhysics.so"};
    static constexpr peach::world::libraries::Library ktx2{"libOneKtx2.so", "one_game_transcode_ktx2",
        "__peachTranscodeKtx2", "Scene.texture could not load libOneKtx2.so"};
    peach::world::libraries::install<physics>(context);
    peach::world::libraries::install<ktx2>(context);
    peach::installSchedulerPolicy(context);
    JSValueRef error = nullptr;
    const int status = host::loopRunEntry(loop.get(), &error);
    if (error) reportException(error);
    if (status && !error) __android_log_print(ANDROID_LOG_ERROR, "One", "Bun entry failed with status %d", status);
    if (status == 0) host::loopRuntimeTurn(loop.get());
    return status == 0;
  }
};

JSValueRef Runtime::call(size_t count, const JSValueRef* args, JSValueRef* error) {
  const auto op = count ? string(context, args[0]) : "";
  const auto code = static_cast<PeachCoreOp>(peach_op_code(op));
  const auto arg = [&](size_t index) {
    return index < count ? args[index] : JSValueMakeUndefined(context);
  };
  const auto record = [&](size_t index) -> Record {
    const auto json = JSValueToStringCopy(context, arg(index), error);
    const auto value = json ? JSValueMakeFromJSONString(context, json) : nullptr;
    if (json) JSStringRelease(json);
    return {context, value && JSValueIsObject(context, value) ? JSValueToObject(context, value, error) : nullptr};
  };
  const auto bytes = [&](size_t index) -> std::span<const uint8_t> {
    const auto input = arg(index);
    if (JSValueGetTypedArrayType(context, input, error) != kJSTypedArrayTypeUint8Array) return {};
    const auto array = JSValueToObject(context, input, error);
    const auto size = JSObjectGetTypedArrayByteLength(context, array, error);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, error);
    const auto* data = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
    return !*error && data ? std::span(data + offset, size) : std::span<const uint8_t>{};
  };
  const auto value = [&](size_t index) { return JSValueToNumber(context, arg(index), error); };
  const auto node = [&](size_t index) { return JSValueToUInt64(context, arg(index), error); };
  if (op == "container" || op == "gestureSwitch" || op == "gestureRemoveSwitch" ||
      op == "textInput" || op == "androidViewFeedback" ||
      op == "configureAndroidStack") {
    const auto removal = op == "gestureRemoveSwitch";
    const auto key = std::make_pair(node(1),
        (removal ? "gestureSwitch" : op) + (op == "container" ? ":" + string(context, arg(2)) : ""));
    std::vector<JSValueRef> retained(removal ? args + count : args, args + count);
    for (const auto value : retained) JSValueProtect(context, value);
    if (const auto found = configurations.find(key); found != configurations.end()) {
      for (const auto value : found->second) JSValueUnprotect(context, value);
      configurations.erase(found);
    }
    if (!removal) configurations.emplace(key, std::move(retained));
  }
  auto result = JSValueMakeUndefined(context);
  peach_status status = PEACH_OK;
  if (code == PeachCoreOp::abiVersion) return number(peach_core_abi_version());
  if (op == "applyAndroidCommit") {
    const auto snapshot = [&](JSValueRef input, JSTypedArrayType kind, auto& output) {
      if (JSValueGetTypedArrayType(context, input, error) != kind) return false;
      const auto array = JSValueToObject(context, input, error);
      const auto length = JSObjectGetTypedArrayLength(context, array, error);
      if (*error) return false;
      if (!length) return true;
      const auto offset = JSObjectGetTypedArrayByteOffset(context, array, error);
      const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
      if (*error || !bytes) return false;
      output.resize(length);
      std::memcpy(output.data(), bytes + offset, length * sizeof(output[0]));
      return true;
    };
    std::vector<uint32_t> words;
    std::vector<uint8_t> bytes;
    if (count != 3 || !snapshot(args[1], kJSTypedArrayTypeUint32Array, words) ||
        !snapshot(args[2], kJSTypedArrayTypeUint8Array, bytes)) {
      if (!*error) *error = text(context, "a commit requires command and payload buffers");
      return result;
    }
    CommitChanges changes;
    const peach::ScrollCommitObserver observer{&changes, stageScrollOptions, stageNodeRelease};
    std::vector<uint32_t> output;
    status = peach::applyBridgeCommit(core, surface, words.data(), words.size(), bytes.data(), bytes.size(),
        [&](size_t length) { output.resize(length); return output.data(); }, true, nullptr, false, &observer);
    if (status != PEACH_OK) {
      char detail[256]{};
      peach_core_last_error(core, detail, sizeof(detail));
      *error = text(context, "commit failed with status " + std::to_string(status) + ": " + detail);
      return result;
    }
    publishCommitChanges(changes);
    const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeUint32Array, output.size(), error);
    if (array) {
      if (auto* storage = JSObjectGetTypedArrayBytesPtr(context, array, error))
        std::memcpy(storage, output.data(), output.size() * sizeof(output[0]));
    }
    return array ? array : result;
  }
#ifdef PEACH_ANDROID_DRAWING
  if (op == "drawingAPI" || op == "drawingAttach" || op == "drawingDetach" || op == "drawingPicture") {
    try {
      if (!drawing && op != "drawingDetach")
        drawing = std::make_unique<peach::android::Drawing>(context,
            [this](auto task) { postHostTask(std::move(task)); });
      if (op == "drawingAPI") return drawing->api(device.scale);
      const auto target = node(1);
      if (*error) return result;
      if (op == "drawingDetach") {
        if (drawing && drawing->views.erase(target)) mountDrawing(target, false);
        return result;
      }
      if (op == "drawingAttach") {
        drawing->views.insert_or_assign(target, nullptr);
        mountDrawing(target, true);
        return result;
      }
      if (count != 3) throw std::invalid_argument("drawingPicture requires a node and picture");
      drawing->picture(target, args[2]);
      if (activity) env->CallVoidMethod(activity, invalidateDrawing, static_cast<jlong>(target));
    } catch (const std::exception& failure) {
      *error = text(context, failure.what());
    }
    return result;
  }
#endif
  if (code == PeachCoreOp::domText) return number(peachJscDOMText(context, core, node(1), count, args, error));
  if (code == PeachCoreOp::domRoute) return number(peachJscDOMRoute(context, core, node(1), count, args, error));
  if (code == PeachCoreOp::selection) return number(peachJscSelection(context, core, surface, count, args, error));
  if (code == PeachCoreOp::querySelector) return peachJscDOMSelector(context, core, node(1), count, args, error);
  if (code == PeachCoreOp::styleSchema) return number(peach_core_style_schema(core));
  if (code == PeachCoreOp::computedStyle) {
    const auto target = node(1);
    const size_t size = peach_node_computed_style(core, target, nullptr, 0);
    const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeUint8Array, size, error);
    if (array && size) {
      auto* bytes = static_cast<uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
      if (bytes) peach_node_computed_style(core, target, bytes, size);
    }
    return array;
  }
  if (op == "normalizeBarColor") {
    const auto color = peach_style_store::packCssColor(string(context, arg(1)));
    return color ? number(*color) : JSValueMakeNull(context);
  }
  if (op == "markdown" || op == "markdownTask" || op == "markdownRelease" ||
      op == "markdownPrefetch") {
    using namespace peach::markdown;
    if (op == "markdownPrefetch") {
      if (JSValueIsString(context, arg(1)))
        HostMarkdown::prefetch(string(context, arg(1)), JSValueToBoolean(context, arg(2)));
      return result;
    }
    if (op == "markdown") {
      auto present = count == 11 && JSValueIsObject(context, arg(10))
          ? JSValueToObject(context, arg(10), error) : nullptr;
      peach_core_impl::SurfaceScope scope(core, surface);
      if (!present || !JSObjectIsFunction(context, present) || !scope || transaction ||
          core->active->layoutBatch) {
        *error = text(context, "markdown requires a presentation callback and an active surface outside a transaction");
        return result;
      }
      const double edit = value(4), first = value(8), end = value(9);
      if (!validInteger(edit, 0, 2) || !validInteger(first, -1, UINT32_MAX) ||
          !validInteger(end, 0, UINT32_MAX) || !JSValueIsString(context, arg(2))) {
        if (!*error) *error = text(context, "invalid markdown source, edit or window");
        return result;
      }
      const auto parent = node(1);
      if (*error) return result;
      const auto mode = static_cast<Edit>(edit);
      const auto configuration = string(context, arg(3));
      JscMarkdownBridge bridge(context, error);
      if (!markdownHost) markdownHost = std::make_unique<HostMarkdown>(core);
      if (first < 0) core->active->layoutBatch.emplace();
      HostUpdate update;
      status = markdownHost->update(parent, surface, string(context, arg(2)),
          configuration, mode, JSValueToBoolean(context, arg(5)),
          JSValueToBoolean(context, arg(6)), JSValueToBoolean(context, arg(7)),
          int64_t(first), uint32_t(end), update);
      if (status == PEACH_OK && update.changed) {
        const JSValueRef response = updateValue(bridge, update);
        if (!*error) JSObjectCallAsFunction(context, present, nullptr, 1, &response, error);
      } else if (status == PEACH_OK) {
        result = number(update.sealedSource);
      }
      if (transaction) {
        peach_txn_abandon(transaction);
        transaction = nullptr;
        pendingCommitChanges.clear();
      }
      if (first < 0) peach_core_impl::finishLayoutBatch(core);
    } else if (op == "markdownTask") {
      const auto parent = node(1);
      const auto block = value(2);
      peach_markdown_task task{};
      status = !markdownHost ? PEACH_E_STATE : !validInteger(block, 0, UINT32_MAX)
          ? PEACH_E_INVALID : markdownHost->toggleTask(parent, uint32_t(block), task);
      if (status == PEACH_OK) {
        JscMarkdownBridge bridge(context, error);
        result = taskValue(bridge, task);
      }
    } else if (markdownHost) {
      status = markdownHost->release(node(1));
    }
    if (status != PEACH_OK && !*error) {
      char detail[256]{};
      peach_core_last_error(core, detail, sizeof(detail));
      *error = text(context, op + " failed with status " + std::to_string(status) + ": " + detail);
    }
    if (!*error) requestFrame(host::kFrameCommit);
    return result;
  }
  if (code == PeachCoreOp::extension) return number(peach_core_extension(string(context, arg(1)).c_str()));
  if (code == PeachCoreOp::cssMaskSupports) {
    const auto name = string(context, arg(1));
    const auto value = string(context, arg(2));
    return JSValueMakeBoolean(context, peach_css_mask_supports(
        name.data(), name.size(), value.data(), value.size()));
  }
  if (code == PeachCoreOp::cssAnimate) {
    const auto target = node(1);
    const auto timing = string(context, arg(3));
    const double duration = value(4), delay = value(5), iterations = value(6);
    const double direction = value(7), fill = value(8);
    const auto input = arg(2);
    if (JSValueGetTypedArrayType(context, input, error) != kJSTypedArrayTypeUint8Array) {
      if (!*error) *error = text(context, "Expected compiled animation bytes");
      return result;
    }
    const auto array = JSValueToObject(context, input, error);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, error);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, error);
    const auto bytes = static_cast<const uint8_t*>(
        JSObjectGetTypedArrayBytesPtr(context, array, error));
    if (*error) return result;
    return number(peach_css_animate(core, target, offset ? bytes + offset : bytes, length,
        timing.data(), timing.size(), duration, delay, iterations, direction, fill));
  }
  if (code == PeachCoreOp::cssAnimation) {
    double times[2]{};
    const auto command = static_cast<peach_animation_command>(value(3));
    const auto state = peach_css_animation(core, node(1), value(2), command, value(4), times);
    const JSValueRef values[] = {number(state), number(times[0]), number(times[1])};
    return JSObjectMakeArray(context, 3, values, error);
  }
  if (code == PeachCoreOp::nodeVector) {
    const uint8_t* bytes = nullptr;
    size_t size = 0;
    uint64_t revision = 0;
    if (peach_vector_read(core, node(1), &bytes, &size, &revision) != PEACH_OK) return result;
    const auto array = JSObjectMakeTypedArray(context, kJSTypedArrayTypeUint8Array, size, error);
    if (array && size) std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, error), bytes, size);
    return array;
  }
  if (code == PeachCoreOp::cssReadState) {
    uint32_t state = 0;
    if (peach_css_read_state(core, node(1), &state) != PEACH_OK) return JSValueMakeNull(context);
    return number(state);
  }
  if (code == PeachCoreOp::cssMaskSupports) {
    const auto name = string(context, arg(1));
    const auto source = string(context, arg(2));
    return JSValueMakeBoolean(context, peach_css_mask_supports(name.data(), name.size(), source.data(), source.size()));
  }
  if (code == PeachCoreOp::querySelector || code == PeachCoreOp::cssAnimate) {
    const size_t index = code == PeachCoreOp::querySelector ? 3 : 2;
    const auto array = JSValueToObject(context, arg(index), error);
    const auto size = JSObjectGetTypedArrayByteLength(context, array, error);
    const auto offset = JSObjectGetTypedArrayByteOffset(context, array, error);
    const auto* bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
    if (offset) bytes += offset;
    if (code == PeachCoreOp::cssAnimate) {
      const auto easing = string(context, arg(3));
      return number(peach_css_animate(core, node(1), bytes, size, easing.data(), easing.size(),
        value(4), value(5), value(6), value(7), value(8)));
    }
    const auto query = static_cast<peach_selector_query>(value(2));
    const auto target = node(1);
    std::vector<peach_node> nodes(peach_css_query_selector(core, target, query, bytes, size, nullptr, 0));
    if (!nodes.empty()) peach_css_query_selector(core, target, query, bytes, size, nodes.data(), nodes.size());
    std::vector<JSValueRef> handles;
    for (const auto handle : nodes) handles.push_back(text(context, std::to_string(handle)));
    return JSObjectMakeArray(context, handles.size(), handles.data(), error);
  }
  if (code == PeachCoreOp::cssAnimation) {
    double values[2]{};
    const auto command = static_cast<peach_animation_command>(value(3));
    const auto state = peach_css_animation(core, node(1), value(2), command, value(4), values);
    JSValueRef result[] = {number(state), number(values[0]), number(values[1])};
    return JSObjectMakeArray(context, 3, result, error);
  }
  if (code == PeachCoreOp::nodeClientRects) {
    const auto values = peachClientRectsValues(core, node(1));
    std::vector<JSValueRef> numbers;
    numbers.reserve(values.size());
    for (const double coordinate : values) numbers.push_back(number(coordinate));
    return JSObjectMakeArray(context, numbers.size(), numbers.data(), error);
  }
  if (code == PeachCoreOp::nodeGeometry) {
    double values[kNodeGeometryValues];
    if (!peachNodeGeometryValues(core, node(1), values)) return JSValueMakeNull(context);
    JSValueRef numbers[kNodeGeometryValues];
    for (int i = 0; i < kNodeGeometryValues; ++i) numbers[i] = number(values[i]);
    return JSObjectMakeArray(context, kNodeGeometryValues, numbers, error);
  }
  if (code == PeachCoreOp::nodeContentSize) {
    double size[2];
    if (!peach_node_content_size(core, node(1), size)) return result;
    const auto dimensions = JSObjectMake(context, nullptr, nullptr);
    set(context, dimensions, "width", number(size[0]));
    set(context, dimensions, "height", number(size[1]));
    return dimensions;
  }
  if (code == PeachCoreOp::readIntersection) {
    double values[kIntersectionValues];
    if (!peachIntersectionValues(core, value(1), values)) return JSValueMakeNull(context);
    JSValueRef numbers[kIntersectionValues];
    for (int i = 0; i < kIntersectionValues; ++i) numbers[i] = number(values[i]);
    return JSObjectMakeArray(context, kIntersectionValues, numbers, error);
  }
  if (code == PeachCoreOp::computedValue) {
    const auto property = string(context, arg(2));
    std::string computed(peach_node_computed_value(core, node(1), property.data(), property.size(), nullptr, 0), '\0');
    peach_node_computed_value(core, node(1), property.data(), property.size(), computed.data(), computed.size());
    return text(context, computed);
  }
  if (code == PeachCoreOp::scrollIntoView) {
    std::vector<JSValueRef> numbers;
    for (const double item : peachScrollIntoViewValues(core, node(1), value(2), value(3))) numbers.push_back(number(item));
    return JSObjectMakeArray(context, numbers.size(), numbers.data(), error);
  }
  if (code == PeachCoreOp::resourceRead) {
    peach_resource_info info{};
    if (peach_resource_read(core, value(1), &info) != PEACH_OK) return JSValueMakeNull(context);
    JSValueRef values[] = {number(info.state), number(info.width), number(info.height)};
    return JSObjectMakeArray(context, 3, values, error);
  }
  if (code == PeachCoreOp::mediaMatch) {
    const auto array = JSValueToObject(context, arg(1), error);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, error);
    const auto bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
    uint32_t matches = 0;
    if (!bytes || peach_css_media_match(core, bytes, length, &matches) != PEACH_OK)
      return JSValueMakeNull(context);
    return JSValueMakeBoolean(context, matches);
  }
  if (code == PeachCoreOp::animationTimes) {
    const auto target = node(1);
    std::vector<double> times(peach_node_css_animation_times(core, target, nullptr, 0));
    if (!times.empty())
      peach_node_css_animation_times(core, target, times.data(), times.size());
    std::vector<JSValueRef> values;
    values.reserve(times.size());
    for (const double time : times) values.push_back(number(time));
    return JSObjectMakeArray(context, values.size(), values.data(), error);
  }
  if (op == "hasHybridView") return JSValueMakeBoolean(context, false);
  if (op == "swiftUIControl") return JSValueMakeNull(context);
  if (op == "deviceMetrics") return metrics();
  if (op == "appState") return text(context, appActive ? "active" : "background");
  if (op == "materialColor" && activity) {
    const auto role = javaString(env, context, arg(1), error);
    if (!role) return JSValueMakeNull(context);
    const auto color = static_cast<jstring>(env->CallObjectMethod(activity, materialColor, role,
        static_cast<jboolean>(JSValueToBoolean(context, arg(2))), static_cast<jboolean>(device.dark)));
    env->DeleteLocalRef(role);
    if (!color) return JSValueMakeNull(context);
    const auto value = jsString(env, context, color);
    env->DeleteLocalRef(color);
    return value;
  }
  if (op == "imageRequest" && activity) {
    const auto url = javaString(env, context, arg(2), error);
    const auto headers = url ? javaString(env, context, arg(3), error) : nullptr;
    if (headers)
      env->CallVoidMethod(activity, requestImage, static_cast<jint>(value(1)), url, headers,
          static_cast<jboolean>(JSValueToBoolean(context, arg(4))));
    if (headers) env->DeleteLocalRef(headers);
    if (url) env->DeleteLocalRef(url);
    return result;
  }
  if (op == "androidNativeSourceCall") {
    const auto payload = javaString(env, context, arg(2), error);
    if (!payload) return JSValueMakeBoolean(context, false);
    const bool accepted = env->CallBooleanMethod(host, callNativeSource,
        static_cast<jint>(value(1)), payload);
    env->DeleteLocalRef(payload);
    return JSValueMakeBoolean(context, accepted);
  }
  if (op == "abortImageRequest" && activity) {
    env->CallVoidMethod(activity, abortImageRequest, static_cast<jint>(value(1)));
    return result;
  }
  if (op == "isImageCached" && activity) {
    const auto url = javaString(env, context, arg(1), error);
    if (!url) return result;
    const bool cached = env->CallBooleanMethod(activity, isImageCached, url);
    env->DeleteLocalRef(url);
    return JSValueMakeBoolean(context, cached);
  }
  if (op == "imagePrefetch" && activity && count >= 2) {
    if (JSValueIsString(context, arg(1))) {
      const auto url = javaString(env, context, arg(1), error);
      if (url) {
        env->CallVoidMethod(activity, prefetchImage, url);
        env->DeleteLocalRef(url);
      }
    } else if (JSValueIsArray(context, arg(1))) {
      JSObjectRef arr = JSValueToObject(context, arg(1), error);
      JSStringRef lenKey = JSStringCreateWithUTF8CString("length");
      const double len = JSValueToNumber(context, JSObjectGetProperty(context, arr, lenKey, error), error);
      JSStringRelease(lenKey);
      const uint32_t limit = std::isfinite(len) && len > 0 ? std::min<uint32_t>(uint32_t(len), 64) : 0;
      for (uint32_t i = 0; i < limit; ++i) {
        JSValueRef item = JSObjectGetPropertyAtIndex(context, arr, i, error);
        if (!JSValueIsString(context, item)) continue;
        const auto url = javaString(env, context, item, error);
        if (url) {
          env->CallVoidMethod(activity, prefetchImage, url);
          env->DeleteLocalRef(url);
        }
      }
    }
    return result;
  }
  if (op == "routeStatusBarHidden") {
    const auto value = arg(1);
    routeStatusBarHidden = JSValueIsBoolean(context, value)
        ? std::optional<bool>(JSValueToBoolean(context, value)) : std::nullopt;
    // a screen that stops overriding hands the bar back to the app, which shows it unless it hid it
    if (!routeStatusBarHidden && !statusBarHidden && activity)
      env->CallVoidMethod(activity, statusBar, JNI_TRUE, JNI_FALSE);
    applyStatusBar();
    return result;
  }
  if (op == "statusBarHidden" || op == "statusBarDarkContent") {
    (op == "statusBarHidden" ? statusBarHidden : statusBarDarkContent) = JSValueToBoolean(context, arg(1));
    applyStatusBar();
    return result;
  }
  if (op == "androidAccessibilityInfo" && activity) {
    const auto query = javaString(env, context, arg(1), error);
    if (!query) return result;
    const auto argument = arg(2);
    const auto announcement = JSValueIsString(context, argument)
        ? javaString(env, context, argument, error) : nullptr;
    const auto response = *error ? 0 : env->CallDoubleMethod(activity, accessibilityInfo,
        query, JSValueIsNumber(context, argument) ? value(2) : 0.0, announcement);
    if (announcement) env->DeleteLocalRef(announcement);
    env->DeleteLocalRef(query);
    return number(response);
  }
  if (op == "gestureSwitchSize" && activity) {
    const auto measured = static_cast<jdoubleArray>(env->CallObjectMethod(activity, switchSize));
    if (!measured) return result;
    double size[2];
    env->GetDoubleArrayRegion(measured, 0, 2, size);
    env->DeleteLocalRef(measured);
    const auto bounds = JSObjectMake(context, nullptr, nullptr);
    set(context, bounds, "width", number(size[0]));
    set(context, bounds, "height", number(size[1]));
    return bounds;
  }
  if ((op == "gestureSwitch" || op == "gestureRemoveSwitch") && activity) {
    const auto spec = op == "gestureSwitch" ? javaString(env, context, arg(2), error) : nullptr;
    if (!*error)
      env->CallVoidMethod(activity, configureSwitch, static_cast<jlong>(node(1)), spec);
    if (spec) env->DeleteLocalRef(spec);
    return result;
  }
  if (op == "platformConstants") {
    const auto constants = JSObjectMake(context, nullptr, nullptr);
    set(context, constants, "Version", number(android_get_device_api_level()));
    return constants;
  }
  if (op == "bundleURL") return text(context, "app://one");
  if (op == "drainEvents") return drainEvents();
  if (code == PeachCoreOp::uiMeasure) return geometry(node(1));
  if (op == "measure" && activity) {
    const auto callback = JSValueToObject(context, arg(2), error);
    if (!callback) return result;
    JSValueProtect(context, callback);
    pendingMeasurements.push_back({node(1), callback});
    requestFrame(host::kFramePaint);
    return result;
  }
  if (op == "uiMeasureLayout") {
    peach_rect frame{};
    return peach_mount_measure_layout(core, node(1), node(2), &frame) == PEACH_OK
        ? rect(frame) : JSValueMakeNull(context);
  }
  if (op == "virtualView") {
    const int renderState = static_cast<int>(value(3));
    auto& view = virtualViews.try_emplace(
        node(1), VirtualView{value(2) != 0 ? 2 : 0, renderState}).first->second;
    view.renderState = renderState;
    return result;
  }
  if (op == "safeAreaProvider") {
    auto& area = safeArea(node(1));
    const bool notify = JSValueToBoolean(context, arg(2));
    if (area.notify != notify) area.sent = false;
    area.notify = notify;
    area.notifyAttachment = JSValueToBoolean(context, arg(3));
    if (!area.notifyAttachment) area.attached = false;
    return result;
  }
  if (op == "safeAreaValues") {
    auto& area = safeArea(node(1));
    const auto values = JSObjectMake(context, nullptr, nullptr);
    for (size_t i = 0; i < area.values.size(); i++) {
      if (!area.values[i]) {
        const peach_value_data data{PEACH_VALUE_NUMBER, {area.metrics[i]}, nullptr, 0};
        status = peach_value_create(core, &data, &area.values[i]);
        if (status != PEACH_OK) {
          *error = text(context, "could not allocate Android safe-area value");
          return result;
        }
      }
      set(context, values, safeAreaFields[i], text(context, std::to_string(area.values[i])));
    }
    return values;
  }
  if (op == "textInput" && activity) {
    const auto props = javaString(env, context, arg(2), error);
    if (props) {
      env->CallVoidMethod(activity, configureInput, static_cast<jlong>(node(1)), props);
      env->DeleteLocalRef(props);
    }
    return result;
  }
  if (op == "textInputCommand" && activity) {
    const auto name = javaString(env, context, arg(2), error);
    const auto inputs = name ? javaString(env, context, arg(3), error) : nullptr;
    if (inputs) {
      env->CallVoidMethod(activity, commandInput, static_cast<jlong>(node(1)), name, inputs);
      env->DeleteLocalRef(inputs);
    }
    if (name) env->DeleteLocalRef(name);
    return result;
  }
  if (op == "systemButton") {
    systemButtons.try_emplace(node(1), 0);
    systemButtonGeneration = 0;
    return result;
  }
  if (op == "textInputRelease") {
    if (activity) env->CallVoidMethod(activity, releaseInput, static_cast<jlong>(node(1)));
    return result;
  }
  if ((op == "holdLaunchScreen" || op == "hideLaunchScreen") && activity) {
    const bool hold = op == "holdLaunchScreen";
    env->CallVoidMethod(activity, launchScreen, static_cast<jboolean>(hold),
        static_cast<jboolean>(!hold && value(1) != 0));
    return result;
  }
  if ((op == "scrollTo" || op == "scrollToEnd" || op == "flashScrollIndicators") && activity) {
    const jint command = op == "scrollTo" ? 0 : op == "scrollToEnd" ? (value(2) == 2 ? 3 : 1) : 2;
    const jdouble x = command == 0 ? value(2) : 0;
    const jdouble y = command == 0 ? value(3) : 0;
    const jboolean animated = command != 2 && value(command == 0 ? 4 : 2) != 0;
    env->CallVoidMethod(activity, commandScroll, static_cast<jlong>(node(1)), command, x, y, animated);
    return result;
  }
  if (op == "container") {
    const auto target = static_cast<jlong>(node(1));
    const auto payload = bytes(3);
    auto reader = peach_container::Reader::open(payload);
    if (!reader || !activity) {
      *error = text(context, "Invalid Android container record");
      return result;
    }
    // the scroll marker and reserved regions take no configuration on Android
    if (reader->kind() == peach_container::kScrollScope) {
      env->CallVoidMethod(activity, configureScrollMarker, target);
      return result;
    }
    if (reader->kind() == peach_container::kReservedRegions) {
      env->CallVoidMethod(activity, configureReservedRegions, target);
      return result;
    }
    if (reader->kind() == peach_container::kMask || reader->kind() == peach_container::kBlur ||
        reader->kind() == peach_container::kEdgeFade) {
      const auto type = javaString(env, context, arg(2), error);
      const auto props = type ? javaBytes(env, payload) : nullptr;
      if (props) {
        env->CallVoidMethod(activity, configureEffect, target, type, props);
        env->DeleteLocalRef(props);
      }
      if (type) env->DeleteLocalRef(type);
      return result;
    }
    if (reader->kind() == peach_container::kKeyboardView) {
      const auto keyboard = peach_container::readKeyboardView(payload);
      if (!keyboard || string(context, arg(2)) != "keyboardController") {
        *error = text(context, "Invalid Android container record");
      } else if (!keyboard->enabled.value_or(true)) {
        keyboardControllers.erase(target);
      } else {
        keyboardControllers.insert(target);
      }
      return result;
    }
    jmethodID method = nullptr;
    switch (reader->kind()) {
      case peach_container::kAndroidMenuTrigger: {
        const double trigger = reader->number(), activation = reader->number();
        if (reader->ok() && trigger >= 0 && trigger <= 0x1fffffffffffff &&
            activation >= 0 && activation <= 3) {
          env->CallVoidMethod(activity, configureMenuTrigger, target,
              static_cast<jlong>(trigger), static_cast<jint>(activation));
          return result;
        }
        break;
      }
      case peach_container::kAndroidKeyboardGestureArea: {
        const jboolean show = reader->flag(), dismiss = reader->flag();
        const jboolean followsFinger = reader->flag(), boxNone = reader->flag();
        const double offset = reader->number();
        if (reader->ok()) {
          env->CallVoidMethod(activity, configureKeyboardGesture, target,
              show, dismiss, followsFinger, boxNone, offset);
          return result;
        }
        break;
      }
      case peach_container::kAndroidProgressBar: method = configureProgress; break;
      case peach_container::kAndroidRefresh: method = configureRefresh; break;
      case peach_container::kAndroidVideo: method = configureVideo; break;
      case peach_container::kAndroidMap: method = configureMap; break;
      case peach_container::kAndroidWebView: method = configureWebView; break;
      case peach_container::kAndroidDOMPresentation: method = configureDOMPresentation; break;
      case peach_container::kAndroidSheet: method = configureSheet; break;
      case peach_container::kAndroidSwipeRow: method = configureSwipeRow; break;
      case peach_container::kTooltip: method = configureTooltip; break;
      case peach_container::kCamera: {
        const auto camera = peach_container::readCamera(payload);
        if (!camera) break;
        cameraZooms.erase(target);
        if (const auto& id = camera->zoomValue) {
          peach_value value = 0;
          const auto end = id->data() + id->size();
          if (std::from_chars(id->data(), end, value).ptr == end && value)
            cameraZooms.emplace(target, CameraZoom{value});
        }
        method = configureCamera;
        break;
      }
      case peach_container::kPager: {
        method = configurePager;
        const peach_core_impl::SurfaceScope scope(core, surface);
        const int pager = scope ? peach_core_impl::surfaceSlot(core, target) : -1;
        if (pager >= 0 && core->active->inputPagers.insert(pager).second) {
          core->active->inputPageHost = this;
          core->active->readInputPage = [](void* host, peach_node page, double& x, double& y) {
            auto& runtime = *static_cast<Runtime*>(host);
            const auto offset = static_cast<jdoubleArray>(runtime.env->CallObjectMethod(
                runtime.activity, runtime.pagerPageOffset, static_cast<jlong>(page)));
            if (!offset) return false;
            double point[2];
            runtime.env->GetDoubleArrayRegion(offset, 0, 2, point);
            runtime.env->DeleteLocalRef(offset);
            x = point[0] / runtime.device.scale;
            y = point[1] / runtime.device.scale;
            return true;
          };
          core->active->cssPositionProjectionDirty = true;
          peach_core_impl::refreshCssPositionProjection(core, false);
        }
        break;
      }
      case peach_container::kAndroidTabs: method = configureTabs; break;
      case peach_container::kAndroidKotlinSource: method = configureKotlinSource; break;
      case peach_container::kAndroidDateInput: method = configureDateInput; break;
      case peach_container::kAndroidRangeInput: method = configureRangeInput; break;
      case peach_container::kAndroidCheckable: method = configureCheckable; break;
      case peach_container::kAndroidSelect: method = configureSelect; break;
      case peach_container::kAndroidToolbar: method = configureToolbar; break;
      case peach_container::kAndroidCompose: method = configureCompose; break;
    }
    if (method) {
      const auto props = javaBytes(env, payload);
      if (props) {
        env->CallVoidMethod(activity, method, target, props);
        env->DeleteLocalRef(props);
      }
    } else {
      *error = text(context, "Invalid Android container record");
    }
    return result;
  }
  if (op == "containerCommand" && activity) {
    const auto command = string(context, arg(2));
    const auto method = command == "takePicture" || command == "startRecording" || command == "stopRecording"
        ? cameraCommand
        : command == "setPage" || command == "setPageWithoutAnimation" || command == "setScrollEnabledImperatively"
        ? commandPager : nullptr;
    if (!method) {
      *error = text(context, "Android container command unavailable: " + command);
      return result;
    }
    const auto name = javaString(env, context, arg(2), error);
    const auto payload = name ? javaString(env, context, arg(3), error) : nullptr;
    if (payload) {
      env->CallVoidMethod(activity, method, static_cast<jlong>(node(1)), name, payload);
      env->DeleteLocalRef(payload);
    }
    if (name) env->DeleteLocalRef(name);
    return result;
  }
  if (op == "androidViewFeedback" && activity) {
    const auto props = javaString(env, context, arg(2), error);
    if (props) {
      env->CallVoidMethod(activity, configureViewFeedback, static_cast<jlong>(node(1)), props);
      env->DeleteLocalRef(props);
    }
    return result;
  }
  if (op == "androidViewHotspot" && activity) {
    env->CallVoidMethod(activity, updateViewHotspot, static_cast<jlong>(node(1)), value(2), value(3));
    return result;
  }
  if (op == "androidViewPressed" && activity) {
    env->CallVoidMethod(activity, setViewPressed, static_cast<jlong>(node(1)),
        static_cast<jboolean>(JSValueToBoolean(context, arg(2))));
    return result;
  }
  if (op == "androidWebViewCommand" && activity) {
    const auto name = javaString(env, context, arg(2), error);
    const auto inputs = name ? javaString(env, context, arg(3), error) : nullptr;
    if (inputs) {
      env->CallVoidMethod(activity, commandWebView, static_cast<jlong>(node(1)), name, inputs);
      env->DeleteLocalRef(inputs);
    }
    if (name) env->DeleteLocalRef(name);
    return result;
  }
  if (op == "showAndroidMenu" && activity) {
    const auto target = static_cast<jlong>(node(1));
    const auto request = static_cast<jint>(value(2)), gravity = static_cast<jint>(value(4));
    const auto payload = bytes(3);
    const auto reader = peach_container::Reader::open(payload);
    if (!reader || reader->kind() != peach_container::kAndroidMenu) {
      *error = text(context, "Invalid Android menu record");
      return result;
    }
    const auto items = javaBytes(env, payload);
    if (!items) return result;
    const auto failure = static_cast<jstring>(
        env->CallObjectMethod(activity, showAndroidMenu, target, request, items, gravity));
    env->DeleteLocalRef(items);
    if (!failure) return JSValueMakeNull(context);
    result = jsString(env, context, failure);
    env->DeleteLocalRef(failure);
    return result;
  }
  if (op == "gestureScrollFind" && activity) {
    if (count < 3) return number(0);
    const auto hostNode = recognizerNode(node(1));
    return number(env->CallIntMethod(activity, gestureScrollFind,
        static_cast<jlong>(hostNode), static_cast<jint>(value(2))));
  }
  if (op == "gestureScrollOffset" && activity) {
    if (count < 2) return JSValueMakeNull(context);
    const auto offset = static_cast<jdoubleArray>(env->CallObjectMethod(
        activity, gestureScrollOffset, static_cast<jint>(value(1))));
    if (!offset) return JSValueMakeNull(context);
    double pair[2]{};
    env->GetDoubleArrayRegion(offset, 0, 2, pair);
    env->DeleteLocalRef(offset);
    const JSValueRef values[2] = {number(pair[0]), number(pair[1])};
    return JSObjectMakeArray(context, 2, values, error);
  }
  if (op == "gestureScrollHold" && activity) {
    if (count >= 6) {
      env->CallVoidMethod(activity, gestureScrollHold,
          static_cast<jint>(value(1)),
          static_cast<jboolean>(value(2) != 0), value(3),
          static_cast<jboolean>(value(4) != 0), value(5));
    }
    return result;
  }
  if (op == "gestureScrollRelease" && activity) {
    if (count >= 2)
      env->CallVoidMethod(activity, gestureScrollRelease, static_cast<jint>(value(1)));
    return result;
  }
  if (op == "gestureResponder" && count == 4)
    return number(peach::negotiateResponder(core, context, args, error));
  if (op == "gestureCurrentResponder") return number(peach_core_current_responder(core));
  if (op == "gestureClearResponder") {
    peach_core_clear_responder(core);
    return result;
  }
  if (op == "log" || op == "error") {
    // log takes a logcat priority, info when it has none
    logLines(op == "error" ? ANDROID_LOG_ERROR
        : JSValueIsNumber(context, arg(2)) ? int(JSValueToNumber(context, arg(2), nullptr)) : ANDROID_LOG_INFO,
        string(context, arg(1)));
    return result;
  }
  if (op == "setCommandKeyHandler" && replaceCallback(commandKeyCallback, arg(1), error)) {
    if (activity) env->CallVoidMethod(activity, setCommandKeysEnabled, static_cast<jboolean>(commandKeyCallback != nullptr));
    return result;
  }
  if (op == "commandRole") {
    const auto role = javaString(env, context, arg(1), error);
    const bool handled = activity && env->CallBooleanMethod(activity, commandRole, role, value(2) != 0);
    env->DeleteLocalRef(role);
    return JSValueMakeBoolean(context, handled);
  }
  if (op == "setLinkHandler" && replaceCallback(linkCallback, arg(1), error)) return result;
  if (op == "setAndroidKeyboardListener" && replaceCallback(keyboardListener, arg(1), error))
    return result;
  if (op == "androidKeyboardFocus" && activity) {
    env->CallVoidMethod(activity, androidKeyboardFocus,
        static_cast<jboolean>(JSValueToBoolean(context, arg(1))));
    return result;
  }
  if (op == "keyboardFocus" || op == "keyboardDismiss") {
    if (activity) env->CallVoidMethod(activity, virtualKeyboardVisibility,
        static_cast<jboolean>(op == "keyboardFocus"));
    return result;
  }
  if (op == "virtualKeyboardOverlaysContent") {
    keyboardOverlaysContent = JSValueToBoolean(context, arg(1));
    peach_css_keyboard_overlays_content(core, surface, keyboardOverlaysContent);
    resizeKeyboardViewport();
    requestFrame(host::kFramePaint);
    const auto frame = virtualKeyboardRect();
    return JSObjectMakeArray(context, frame.size(), frame.data(), error);
  }
  if (op == "configureAndroidStack") {
    if (!JSValueIsArray(context, arg(2)) || !JSValueIsArray(context, arg(3)) ||
        !JSValueIsArray(context, arg(5))) {
      *error = text(context, "Invalid Android stack");
      return result;
    }
    if (!activity) return JSValueMakeBoolean(context, true);
    const auto numbers = [&](int index) -> jlongArray {
      const auto list = JSValueToObject(context, arg(index), error);
      const auto length = JSValueToUInt64(context, get(context, list, "length"), error);
      if (*error || length > INT32_MAX) return nullptr;
      std::vector<jlong> values(length);
      for (uint32_t i = 0; i < length; i++)
        values[i] = JSValueToUInt64(context,
            JSObjectGetPropertyAtIndex(context, list, i, error), error);
      if (*error) return nullptr;
      const auto array = env->NewLongArray(length);
      if (array && length) env->SetLongArrayRegion(array, 0, length, values.data());
      return array;
    };
    const auto screens = numbers(2);
    const auto leaving = numbers(3);
    const auto animations = numbers(5);
    if (screens && leaving && animations &&
        env->GetArrayLength(screens) == env->GetArrayLength(animations))
      env->CallVoidMethod(activity, configureStack, static_cast<jlong>(node(1)), screens, leaving,
          static_cast<jboolean>(JSValueToBoolean(context, arg(4))), animations);
    else if (!*error)
      *error = text(context, "Invalid Android stack screens");
    env->DeleteLocalRef(animations);
    env->DeleteLocalRef(screens);
    env->DeleteLocalRef(leaving);
    return JSValueMakeBoolean(context, true);
  }
  if (op == "setBackHandler" && replaceCallback(backCallback, arg(1), error)) {
    if (activity) env->CallVoidMethod(activity, setBackEnabled,
        static_cast<jboolean>(backCallback != nullptr));
    return result;
  }
  if (op == "initialURL" && activity) {
    const auto url = static_cast<jstring>(env->CallObjectMethod(activity, initialURL));
    const auto value = jsString(env, context, url);
    if (url) env->DeleteLocalRef(url);
    return value;
  }
  if ((op == "canOpenURL" || op == "openURL" || op == "openSettings") && activity) {
    const jint operation = op == "canOpenURL" ? 0 : op == "openURL" ? 1 : 2;
    const auto url = operation == 2 ? nullptr : javaString(env, context, arg(1), error);
    const bool handled = env->CallBooleanMethod(activity, handleIntent, operation, url);
    if (url) env->DeleteLocalRef(url);
    return JSValueMakeBoolean(context, handled);
  }
  if (op == "androidAppInfo") {
    const auto fields = static_cast<jobjectArray>(env->CallObjectMethod(host, appInfo));
    const auto info = JSObjectMake(context, nullptr, nullptr);
    constexpr std::array keys{"version", "build", "applicationId"};
    for (size_t index = 0; index < keys.size(); index++) {
      const auto field = static_cast<jstring>(env->GetObjectArrayElement(fields, index));
      set(context, info, keys[index], jsString(env, context, field));
      if (field) env->DeleteLocalRef(field);
    }
    env->DeleteLocalRef(fields);
    return info;
  }
  if (op == "androidFontLoaded" && activity) {
    const auto family = javaString(env, context, arg(1), error);
    if (!family) return result;
    const bool loaded = env->CallBooleanMethod(activity, isFontLoaded, family);
    env->DeleteLocalRef(family);
    return JSValueMakeBoolean(context, loaded);
  }
  if (op == "androidStorage") {
    const auto method = javaString(env, context, arg(1), error);
    if (!method) return result;
    const auto key = count > 2 ? javaString(env, context, arg(2), error) : nullptr;
    const auto value = count > 3 ? javaString(env, context, arg(3), error) : nullptr;
    const auto response = *error ? nullptr : static_cast<jstring>(
        env->CallObjectMethod(host, androidStorage, method, key, value));
    env->DeleteLocalRef(method);
    if (key) env->DeleteLocalRef(key);
    if (value) env->DeleteLocalRef(value);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (!response) {
      if (!*error) *error = text(context, "E_STORAGE_IO: Could not access Android app storage");
      return result;
    }
    const auto data = jsJson(env, context, response);
    env->DeleteLocalRef(response);
    return data ? data : result;
  }
  // a synchronous One service call: (service, method, options JSON) to a {value} or {error} reply
  if (op == "androidServiceSync") {
    const auto service = javaString(env, context, arg(1), error);
    if (!service) return result;
    const auto method = javaString(env, context, arg(2), error);
    const auto options = *error ? nullptr : javaString(env, context, arg(3), error);
    const auto reply = *error ? nullptr : static_cast<jstring>(
        env->CallObjectMethod(host, serviceSync, service, method, options));
    env->DeleteLocalRef(service);
    if (method) env->DeleteLocalRef(method);
    if (options) env->DeleteLocalRef(options);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (!reply) {
      if (!*error) *error = text(context, "E_NATIVE_SOURCE: Android service could not read its backing store");
      return result;
    }
    const auto value = jsJson(env, context, reply);
    env->DeleteLocalRef(reply);
    return value ? value : result;
  }
  if (op == "androidMotionAvailability")
    return number(activity ? env->CallIntMethod(activity, motionAvailability) : 0);
  if (op == "androidSpeechCapability") {
    const bool recognition = string(context, arg(1)) == "recognition";
    const auto capability = activity
        ? env->CallIntMethod(activity, speechCapability, static_cast<jboolean>(recognition))
        : 0;
    return recognition ? JSValueMakeBoolean(context, capability != 0) : number(capability);
  }
  if (op == "localAuthenticationStatus") {
    const auto status = activity
        ? static_cast<jstring>(env->CallObjectMethod(activity, localAuthenticationStatus))
        : nullptr;
    if (!status) {
      const auto info = JSObjectMake(context, nullptr, nullptr);
      set(context, info, "available", JSValueMakeBoolean(context, false));
      set(context, info, "biometryType", text(context, "none"));
      return info;
    }
    const auto info = jsJson(env, context, status);
    env->DeleteLocalRef(status);
    return info ? info : result;
  }
  if (op == "localAuthenticate") {
    if (!activity || localAuthenticationCallback || !JSValueIsString(context, arg(1)) ||
        !JSValueIsObject(context, arg(2))) return JSValueMakeBoolean(context, false);
    const auto callback = JSValueToObject(context, arg(2), error);
    if (!JSObjectIsFunction(context, callback)) return JSValueMakeBoolean(context, false);
    const auto reason = javaString(env, context, arg(1), error);
    if (!reason) return JSValueMakeBoolean(context, false);
    const bool started = env->CallBooleanMethod(activity, authenticateLocally, reason);
    env->DeleteLocalRef(reason);
    if (started) {
      JSValueProtect(context, callback);
      localAuthenticationCallback = callback;
    }
    return JSValueMakeBoolean(context, started);
  }
  if (op == "passkeysAvailable")
    return JSValueMakeBoolean(context, activity && env->CallBooleanMethod(activity, passkeysAvailable));
  if (op == "passkeysCreate" || op == "passkeysGet") {
    if (!activity || passkeyResolve || !JSValueIsString(context, arg(1))) {
      const auto message = text(context, passkeyResolve ? "A passkey request is already in progress"
                                                       : "Passkeys need an active app window and request options");
      *error = JSObjectMakeError(context, 1, &message, nullptr);
      return result;
    }
    const auto json = javaString(env, context, arg(1), error);
    if (!json) return result;
    const auto promise = JSObjectMakeDeferredPromise(context, &passkeyResolve, &passkeyReject, error);
    if (promise) {
      JSValueProtect(context, passkeyResolve);
      JSValueProtect(context, passkeyReject);
      if (!env->CallBooleanMethod(activity, performPasskey, static_cast<jboolean>(op == "passkeysCreate"), json)) {
        const auto message = text(context, "Passkeys require an available Credential Manager");
        finishPasskey(JSValueMakeNull(context), message);
      }
    }
    env->DeleteLocalRef(json);
    return promise ? promise : result;
  }
  if (op == "notificationsCommand" && activity) {
    const auto method = javaString(env, context, arg(1), error);
    if (!method) return result;
    const auto input = javaString(env, context, arg(2), error);
    const auto reply = input ? static_cast<jstring>(env->CallObjectMethod(
        activity, notificationsCommand, method, input)) : nullptr;
    env->DeleteLocalRef(method);
    if (input) env->DeleteLocalRef(input);
    const auto decoded = jsJson(env, context, reply);
    if (reply) env->DeleteLocalRef(reply);
    if (!decoded || !JSValueIsObject(context, decoded)) {
      const auto message = text(context, "Android returned an invalid notification result");
      *error = JSObjectMakeError(context, 1, &message, nullptr);
      return result;
    }
    const auto object = JSValueToObject(context, decoded, nullptr);
    const auto failure = get(context, object, "error");
    if (JSValueIsString(context, failure)) {
      *error = JSObjectMakeError(context, 1, &failure, nullptr);
      return result;
    }
    return get(context, object, "result");
  }
  if (op == "notificationsEvents" && replaceCallback(notificationListener, arg(1), error))
    return result;
  if (op == "notificationsRequestPermission")
    return JSValueMakeBoolean(context, activity && env->CallBooleanMethod(activity, requestNotificationPermission));
  if (op == "notificationsPushEnabled")
    return JSValueMakeBoolean(context, activity && env->CallBooleanMethod(activity, notificationsPushEnabled));
  if (op == "androidHapticFeedback" && activity) {
    const auto feedback = javaString(env, context, arg(1), error);
    if (feedback) {
      env->CallVoidMethod(activity, androidHapticFeedback, feedback);
      env->DeleteLocalRef(feedback);
    }
    return result;
  }
  if (op == "openAndroidFile") {
    if (!activity || !JSValueIsString(context, arg(1)))
      return text(context, "Android file viewing requires an active window and a file URL.");
    const auto uri = javaString(env, context, arg(1), error);
    if (!uri) return result;
    const auto mime = JSValueIsString(context, arg(2))
        ? javaString(env, context, arg(2), error) : nullptr;
    const auto reason = static_cast<jstring>(env->CallObjectMethod(activity, openFile, uri, mime));
    const auto value = jsString(env, context, reason);
    env->DeleteLocalRef(uri);
    if (mime) env->DeleteLocalRef(mime);
    if (reason) env->DeleteLocalRef(reason);
    return value;
  }
  if (op == "defaultBack" && activity) {
    env->CallVoidMethod(activity, defaultBack);
    return result;
  }
  if (op == "showShare" && activity) {
    jstring labels[3]{};
    for (size_t index = 0; index < 3; index++) {
      const auto label = arg(index + 1);
      if (JSValueIsString(context, label)) labels[index] = javaString(env, context, label, error);
    }
    const bool shown = env->CallBooleanMethod(activity, showShare, labels[0], labels[1], labels[2]);
    for (const auto label : labels) if (label) env->DeleteLocalRef(label);
    return JSValueMakeBoolean(context, shown);
  }
  if (op == "showAlert" && activity && count == 9 && JSValueIsObject(context, arg(8))) {
    const auto callback = JSValueToObject(context, arg(8), error);
    if (!JSObjectIsFunction(context, callback)) return JSValueMakeBoolean(context, false);
    jstring labels[5]{};
    for (size_t index = 0; index < 5; index++) {
      const auto label = arg(index + 1);
      if (JSValueIsString(context, label)) labels[index] = javaString(env, context, label, error);
    }
    jobjectArray items = nullptr;
    if (JSValueIsArray(context, arg(6))) {
      const auto source = JSValueToObject(context, arg(6), error);
      const auto length = static_cast<jsize>(JSValueToNumber(context, get(context, source, "length"), error));
      const auto stringType = env->FindClass("java/lang/String");
      items = env->NewObjectArray(length, stringType, nullptr);
      env->DeleteLocalRef(stringType);
      for (jsize index = 0; items && index < length; index++) {
        const auto item = JSObjectGetPropertyAtIndex(context, source, index, error);
        const auto label = javaString(env, context, item, error);
        env->SetObjectArrayElement(items, index, label);
        if (label) env->DeleteLocalRef(label);
      }
    }
    const jint id = ++nextAlert;
    JSValueProtect(context, callback);
    alerts.emplace(id, callback);
    const jboolean cancelable = JSValueToBoolean(context, arg(7));
    const auto shown = env->CallBooleanMethod(activity, showAlert, id, labels[0], labels[1],
        labels[2], labels[3], labels[4], items, cancelable);
    for (const auto label : labels) if (label) env->DeleteLocalRef(label);
    if (items) env->DeleteLocalRef(items);
    if (!shown) {
      alerts.erase(id);
      JSValueUnprotect(context, callback);
    }
    return JSValueMakeBoolean(context, shown);
  }
  if (op == "requestFrame") {
    requestFrame(host::kFrameExternal);
    return result;
  }
  if (op == "gpuAPI") {
    if (const auto api = nativeGPU()) return api;
    return result;
  }
  if (op == "gpuCanvas") {
    const auto target = node(1);
    uint32_t width, height;
    if (peach_node_canvas_size(core, target, &width, &height) != PEACH_OK || !nativeGPU())
      return JSValueMakeNull(context);
    gpu.canvas(target);
    if (activity) env->CallVoidMethod(activity, configureGPU, static_cast<jlong>(target));
    return PeachWebGPUMakeHTMLCanvasContext(context,
      [this, target](uint32_t* w, uint32_t* h) {
        return peach_node_canvas_size(core, target, w, h) == PEACH_OK;
      }, [this] {
        requestFrame(host::kFramePaint);
      }, [this, target](WGPUDevice device, WGPUTexture texture, bool opaque) {
        gpu.present(target, wgpu::Device(device), wgpu::Texture(texture), opaque);
      }, [this, target] {
        gpu.clear(target);
        requestFrame(host::kFramePaint);
      });
  }
  if (op == "resetGPUCanvas" && count == 2 && JSValueIsObject(context, arg(1))) {
    PeachWebGPUResetHTMLCanvasContext(context, JSValueToObject(context, arg(1), error));
    return result;
  }
  if (op == "skinRipple" && count == 4) {
    if (activity) {
      const auto code = javaString(env, context, arg(2), error);
      if (!code) return result;
      env->CallVoidMethod(activity, captureSkinRipple, code, value(3));
      env->DeleteLocalRef(code);
    }
    return result;
  }
  if (op == "captureElement" && count == 8) {
    JSObjectRef resolve = nullptr, reject = nullptr;
    const auto promise = JSObjectMakeDeferredPromise(context, &resolve, &reject, error);
    if (!promise) return result;
    if (!activity || !captureElement) {
      const JSValueRef nullVal = JSValueMakeNull(context);
      JSObjectCallAsFunction(context, resolve, nullptr, 1, &nullVal, nullptr);
      return promise;
    }
    const int request = nextElementCapture++;
    JSValueProtect(context, resolve);
    elementCaptures.emplace(request, resolve);
    env->CallVoidMethod(activity, captureElement,
        static_cast<jint>(request), static_cast<jlong>(node(1)),
        JSValueToBoolean(context, arg(2)) ? JNI_TRUE : JNI_FALSE,
        value(3), value(4), value(5), value(6), value(7));
    return promise;
  }
  if (op == "layerShader" && (count == 5 || count == 6)) {
    if (count == 6 && JSValueIsNull(context, arg(2))) {
      gpu.animate(node(1), JSValueToBoolean(context, arg(5)));
      requestFrame(host::kFramePaint);
      return result;
    }
    const auto target = node(1);
    const auto size = value(4);
    const bool content = JSValueIsString(context, arg(3)) && string(context, arg(3)) == "content";
    if ((!content && JSValueToBoolean(context, arg(3))) || (content && size < 96) ||
        !peach::gpu::shaderUniformSize(size))
      return JSValueMakeBoolean(context, false);
    JSObjectRef resolve = nullptr, reject = nullptr;
    const auto promise = JSObjectMakeDeferredPromise(context, &resolve, &reject, error);
    if (!promise) return result;
    JSValueProtect(context, resolve);
    gpu.prepareShaders([this, target, size = static_cast<size_t>(size), resolve, content,
                        source = string(context, arg(2))](bool ready) mutable {
      postHostTask([this, target, size, resolve, ready, content, source = std::move(source)]() mutable {
        const bool mounted = ready && activity && peach_core_impl::slotOf(core, target) >= 0;
        if (mounted) {
          gpu.configure(target, std::move(source), size, content);
          env->CallVoidMethod(activity, configureGPU, static_cast<jlong>(target));
        }
        const auto accepted = JSValueMakeBoolean(context, mounted);
        invoke(resolve, 1, &accepted);
        JSValueUnprotect(context, resolve);
      });
    });
    return promise;
  }
  if (op == "layerShaderBind" && count == 5) {
    const double offset = value(2), components = value(4);
    if (!(offset >= 0 && offset <= UINT32_MAX && offset == std::floor(offset) &&
          components >= 1 && components <= 4 && components == std::floor(components)))
      return result;
    if (gpu.bind(node(1), uint32_t(offset),
        std::strtoull(string(context, arg(3)).c_str(), nullptr, 10), uint32_t(components)))
      requestFrame(host::kFramePaint);
    return result;
  }
  if (op == "layerShaderEffect" && count == 5) {
    const bool bound = JSValueIsString(context, arg(4));
    const auto binding = bound ? string(context, arg(4)) : "";
    const auto active = binding == "auto" || (!bound && JSValueToBoolean(context, arg(4)));
    if (gpu.effect(node(1), node(2), active, std::strtoull(binding.c_str(), nullptr, 10)))
      requestFrame(host::kFramePaint);
    return result;
  }
  if (op == "layerShaderUniforms" && count == 3) {
    if (JSValueGetTypedArrayType(context, arg(2), error) != kJSTypedArrayTypeUint8Array)
      return result;
    const auto target = node(1);
    const auto data = JSValueToObject(context, arg(2), error);
    const auto size = JSObjectGetTypedArrayByteLength(context, data, error);
    if (const auto bytes = JSObjectGetTypedArrayBytesPtr(context, data, error))
      gpu.write(target, bytes, size);
    return result;
  }
  if (code == PeachCoreOp::createSurface) {
    plainSurface = JSValueToBoolean(context, arg(1));
    // a plain app's links open through the platform (native-core.ts openLink)
    peach_css_set_dom_capabilities(core, plainSurface ? PEACH_DOM_OPENS_LINKS | PEACH_DOM_ANDROID_CHECKABLES |
        PEACH_DOM_ANDROID_BUTTON : 0);
    if (plainSurface) {
      readMaterialText();
      publishMaterialColors();
    }
    status = peach_surface_create(core, &device, &surface);
    if (status == PEACH_OK) status = peach_scroll_host(core, surface, PEACH_SCROLL_HOST_PLATFORM);
    if (status == PEACH_OK && keyboardOverlaysContent)
      peach_css_keyboard_overlays_content(core, surface, true);
    if (status == PEACH_OK && plainSurface) {
      statusBarDarkContent = !device.dark;
      applyStatusBar();
    }
    result = number(surface);
  } else if (code == PeachCoreOp::setDevice) status = peach_surface_set_device(core, surface, &device);
  else if (code == PeachCoreOp::setRoot) status = peach_surface_set_root(core, surface, node(1));
  else if (code == PeachCoreOp::destroySurface) {
    host::loopClearFrameCallbacks(loop.get());
    for (const auto& [node, area] : safeAreas)
      for (const auto value : area.values) if (value) peach_value_release(core, value);
    safeAreas.clear();
    virtualViews.clear();
    keyboardControllers.clear();
    for (const auto& entry : scrollOptions) publishScrollOptions(entry.first, nullptr);
    scrollOptions.clear();
    pendingCommitChanges.clear();
    retiredMounts.clear();
    cameraZooms.clear();
    systemButtons.clear();
    markdownHost.reset();

#ifdef PEACH_ANDROID_DRAWING
    if (drawing) {
      for (const auto& entry : drawing->views) mountDrawing(entry.first, false);
      drawing->views.clear();
    }
#endif
    peach_surface_destroy(core, surface);
    surface = 0;
  } else if (code == PeachCoreOp::begin) status = peach_txn_begin(core, surface, &transaction);
  else if (code == PeachCoreOp::create) {
    peach_node created = 0;
    status = peach_txn_create(transaction, static_cast<peach_node_kind>(value(1)), &created);
    result = text(context, std::to_string(created));
  } else if (code == PeachCoreOp::insert) status = peach_txn_insert(transaction, node(1), node(2), node(3));
  else if (code == PeachCoreOp::remove) status = peach_txn_remove(transaction, node(1));
  else if (code == PeachCoreOp::release) {
    const auto target = node(1);
    status = peach_txn_release(transaction, target);
    if (status == PEACH_OK) stageNodeRelease(&pendingCommitChanges, target);
  }
  else if (code == PeachCoreOp::setText) {
    const auto content = string(context, arg(2));
    status = peach_txn_set_text(transaction, node(1), content.data(), content.size());
  } else if (code == PeachCoreOp::setParagraph) {
    const auto source = record(2);
    peach_paragraph_props props{};
    props.number_of_lines = source.integer("numberOfLines");
    props.ellipsize_mode = source.integer("ellipsizeMode");
    props.adjusts_font_size_to_fit = JSValueToBoolean(context, source.at("adjustsFontSizeToFit"));
    props.minimum_font_scale = source.number("minimumFontScale");
    props.text_align = PEACH_ENUM_textAlign_COUNT;
    props.writing_direction = PEACH_ENUM_writingDirection_auto;
    props.include_font_padding = JSValueToBoolean(context, source.at("includeFontPadding"));
    props.text_align_vertical = PEACH_ENUM_textAlignVertical_auto;
    props.metrics = source.integer("metrics");
    status = source.object ? peach_txn_set_paragraph(transaction, node(1), &props) : PEACH_E_INVALID;
  } else if (code == PeachCoreOp::setScroll) {
    const auto source = record(2);
    const auto offsets = source.child("snapOffsets");
    std::vector<double> snapOffsets(offsets.integer("length"));
    for (size_t index = 0; index < snapOffsets.size(); index++)
      snapOffsets[index] = JSValueToNumber(context, JSObjectGetPropertyAtIndex(
          context, offsets.object, index, error), error);
    peach_scroll_props props{};
    props.flags = source.integer("flags");
    props.always_bounce = static_cast<peach_toggle>(source.integer("alwaysBounce"));
    props.deceleration = static_cast<peach_deceleration>(source.integer("deceleration"));
    props.deceleration_rate = source.number("decelerationRate");
    props.snap_interval = source.number("snapInterval");
    props.snap_alignment = static_cast<peach_snap_alignment>(source.integer("snapAlignment"));
    props.snap_offsets = snapOffsets.data();
    props.snap_offset_count = snapOffsets.size();
    const auto contentOffset = source.child("contentOffset");
    if (contentOffset.object) {
      props.flags |= PEACH_SCROLL_CONTENT_OFFSET;
      props.content_offset_x = contentOffset.number("x");
      props.content_offset_y = contentOffset.number("y");
    }
    const auto target = node(1);
    status = source.object ? peach_txn_set_scroll(transaction, target, &props) : PEACH_E_INVALID;
    if (status == PEACH_OK) stageScrollOptions(&pendingCommitChanges, target, props);
  } else if (code == PeachCoreOp::addRecognizer || code == PeachCoreOp::setRecognizer) {
    const auto input = arg(2);
    if (JSValueGetTypedArrayType(context, input, error) != kJSTypedArrayTypeUint8Array) {
      status = PEACH_E_INVALID;
    } else {
      const auto array = JSValueToObject(context, input, error);
      const auto length = JSObjectGetTypedArrayByteLength(context, array, error);
      const auto offset = JSObjectGetTypedArrayByteOffset(context, array, error);
      const auto bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
      const auto record = offset ? bytes + offset : bytes;
      const peach::RecognizerRecord desc(record, length, [](peach_recognizer value) { return value; });
      peach_recognizer created = 0;
      status = !desc.valid ? PEACH_E_INVALID : code == PeachCoreOp::addRecognizer
          ? peach_txn_add_recognizer(transaction, node(1), &desc.value, &created)
          : peach_txn_set_recognizer(transaction, node(1), &desc.value);
      if (created) result = text(context, std::to_string(created));
    }
  } else if (code == PeachCoreOp::removeRecognizer) {
    status = peach_txn_remove_recognizer(transaction, node(1));
  } else if (code == PeachCoreOp::setRecognizerState) {
    status = peach_core_set_recognizer_state(core, node(1), static_cast<peach_gesture_state>(value(2)), value(3));
  } else if (code == PeachCoreOp::bindList) {
    status = peach_txn_list_bind(transaction, node(1), static_cast<uint32_t>(value(2)));
  } else if (code == PeachCoreOp::setStyle || code == PeachCoreOp::setAccessibility || code == PeachCoreOp::setVector || code == PeachCoreOp::setList ||
             code == PeachCoreOp::setCssElement || code == PeachCoreOp::setCssSheet) {
    const bool sheet = code == PeachCoreOp::setCssSheet;
    const auto target = sheet ? 0 : node(1);
    const auto input = arg(sheet ? 4 : 2);
    if (JSValueGetTypedArrayType(context, input, error) != kJSTypedArrayTypeUint8Array) {
      status = PEACH_E_INVALID;
    } else {
      const auto array = JSValueToObject(context, input, error);
      const auto length = JSObjectGetTypedArrayByteLength(context, array, error);
      const auto offset = JSObjectGetTypedArrayByteOffset(context, array, error);
      const auto bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
      const auto record = offset ? bytes + offset : bytes;
      if (sheet) status = peach_txn_css_sheet(transaction, static_cast<peach_css_sheet_op>(value(1)),
          static_cast<uint32_t>(value(2)), static_cast<int32_t>(value(3)), record, length);
      else if (code == PeachCoreOp::setCssElement) status = peach_txn_css_element(transaction, target, record, length);
      else if (code == PeachCoreOp::setStyle)
        status = (count > 3 && value(3) ? peach_txn_replace_style : peach_txn_set_style)(transaction, target, record, length);
      else if (code == PeachCoreOp::setAccessibility) status = peach_txn_set_accessibility(transaction, target, record, length);
      else if (code == PeachCoreOp::setList) status = peach_txn_list_set_record(transaction, target, record, length);
      else status = peach_txn_set_vector(transaction, target, record, length);
    }
  } else if (code == PeachCoreOp::resourceCreate) {
    const auto url = string(context, arg(1));
    peach_resource resource = 0;
    status = peach_resource_create(core, url.data(), url.size(), &resource);
    result = number(resource);
  } else if (code == PeachCoreOp::resourceRelease) peach_resource_release(core, value(1));
  else if (op == "fontRegistered") {
    const auto family = string(context, arg(1));
    peach_atom atom = 0;
    status = peach_core_atom(core, family.data(), family.size(), &atom);
    if (status == PEACH_OK) {
      peachAndroidTextInvalidate();
      status = peach_core_font_registered(core, atom);
    }
    if (status == PEACH_OK) requestFrame(host::kFrameInput);
  } else if (op == "assetURL") {
    const auto name = string(context, arg(1));
    const bool bundled = count == 2;
    if (activity && (bundled || name.ends_with(".ttf") || name.ends_with(".otf") || name.starts_with("audio-"))) {
      const auto file = javaString(env, context, arg(1), error);
      const auto bytes = bundled ? nullptr : javaString(env, context, arg(2), error);
      const auto url = static_cast<jstring>(env->CallObjectMethod(activity, embeddedAssetURL, file, bytes));
      env->DeleteLocalRef(file);
      env->DeleteLocalRef(bytes);
      if (!url) {
        *error = text(context, "Could not open app asset " + name);
        return result;
      }
      const auto value = jsString(env, context, url);
      env->DeleteLocalRef(url);
      return value;
    }
    const auto data = string(context, arg(2));
    return text(context, "data:application/octet-stream;base64," + data);
  } else if (code == PeachCoreOp::setImage) status = peach_txn_set_image(transaction, node(1), value(2));
  else if (code == PeachCoreOp::observe) status = peach_txn_observe(transaction, node(1), value(2));
  else if (op == "listItemFrame") {
    peach_list_item_record item{};
    status = peach_list_item_read(core, node(1), static_cast<uint32_t>(value(2)), &item);
    if (status == PEACH_OK) {
      const auto frame = rect(item.frame);
      set(context, frame, "measured", JSValueMakeBoolean(context, item.measured != 0));
      result = frame;
    }
  } else if (code == PeachCoreOp::listPlan) {
    const double sequence = value(2);
    if (!(sequence >= 0 && sequence <= UINT32_MAX && sequence == std::floor(sequence))) status = PEACH_E_INVALID;
    else result = peach::jsc::jsValue(context, peach::list::planValue(core, node(1), uint32_t(sequence)), error);
  } else if (code == PeachCoreOp::nodeFrame || code == PeachCoreOp::nodeBoundingClientRect) {
    peach_rect frame{};
    status = code == PeachCoreOp::nodeBoundingClientRect ? peach_node_bounding_client_rect(core, node(1), &frame)
                                           : peach_node_frame(core, node(1), &frame);
    result = rect(frame);
  } else if (code == PeachCoreOp::hitTest) return text(context, std::to_string(peach_mount_hit_test_in_root(core, surface, node(3), value(1), value(2))));
  else if (code == PeachCoreOp::accessibilityName) {
    const auto read = [&](auto property) {
      std::string value(property(core, node(1), nullptr, 0), '\0');
      if (!value.empty()) property(core, node(1), value.data(), value.size());
      return text(context, value);
    };
    const JSValueRef name[]{read(peach_accessibility_label), read(peach_accessibility_description)};
    result = JSObjectMakeArray(context, 2, name, error);
  }
  else if (op == "scrollAnchor") {
    const double index = value(3), threshold = value(4);
    if (!(index >= 0 && index <= UINT32_MAX && index == std::floor(index)) || !std::isfinite(threshold))
      status = PEACH_E_INVALID;
    else status = peach_mount_scroll_anchor(core, node(1), node(2), static_cast<uint32_t>(index), threshold);
  }
  else if (code == PeachCoreOp::setScrollOffset) status = peach_core_scroll_to(core, node(1), value(2), value(3), value(4));
  else if (code == PeachCoreOp::motion) {
    const auto input = bytes(2);
    const peach::MotionRecord kernel(input.data(), input.size());
    status = kernel.bind(core, node(1), value(3), node(4), value(5));
  } else if (code == PeachCoreOp::setFocus) {
    const peach_focus_record record{static_cast<uint32_t>(value(2)), static_cast<int32_t>(value(3))};
    status = peach_txn_set_focus(transaction, node(1), &record);
  } else if (code == PeachCoreOp::setFocusClient) {
    status = setFocusClient(count > 1 ? args[1] : JSValueMakeNull(context), error);
  } else if (code == PeachCoreOp::focus || code == PeachCoreOp::focused) {
    peach_focus_change change{};
    uint32_t visible = 0;
    const double origin = value(2);
    if (code == PeachCoreOp::focused) change.next = peach_focus_current(core, surface, &visible);
    else if (origin >= PEACH_FOCUS_ORIGIN_SCRIPT && origin <= PEACH_FOCUS_ORIGIN_PRESS_CANCEL)
      status = peach_focus_set(core, surface, node(1), static_cast<peach_focus_origin>(origin), &change);
    else status = PEACH_E_INVALID;
    const JSValueRef previous = text(context, std::to_string(change.previous));
    const JSValueRef next = text(context, std::to_string(change.next));
    const JSValueRef shown = JSValueMakeBoolean(context, code == PeachCoreOp::focused ? visible : change.visible);
    const JSValueRef focusValues[]{previous, next, shown};
    if (status == PEACH_OK)
      result = code == PeachCoreOp::focused ? JSObjectMakeArray(context, 2, focusValues + 1, error)
                               : JSObjectMakeArray(context, 3, focusValues, error);
  }
  else if (code == PeachCoreOp::cssState) status = peach_css_state(core, surface, node(1), value(2), value(3));
  else if (code == PeachCoreOp::unobserveIntersection) status = peach_core_unobserve_intersection(core, value(1));
  else if (code == PeachCoreOp::observeIntersection) {
    const auto array = JSValueToObject(context, arg(4), error);
    const auto length = JSObjectGetTypedArrayByteLength(context, array, error);
    const auto bytes = static_cast<const uint8_t*>(JSObjectGetTypedArrayBytesPtr(context, array, error));
    status = peachObserveIntersectionRecord(core, value(1), node(2), node(3), bytes, length);
  }
  else if (code == PeachCoreOp::commit) {
    if (transaction) transaction->deferLayout = true;
    status = peach_txn_commit(transaction);
    if (status == PEACH_OK) {
      transaction = nullptr;
      publishCommitChanges(pendingCommitChanges);
    }
  } else if (code == PeachCoreOp::abandon) {
    peach_txn_abandon(transaction);
    transaction = nullptr;
    pendingCommitChanges.clear();
  } else {
    *error = text(context, "Android host operation unavailable: " + op);
    return result;
  }
  if (status != PEACH_OK && !*error) {
    char detail[256]{};
    peach_core_last_error(core, detail, sizeof(detail));
    *error = text(context, op + " failed with status " + std::to_string(status) + ": " + detail);
  }
  return result;
}

Runtime runtime;

bool nextFrame(double* nowSec, double* targetSec, double* intervalSec) {
  return host::loopNextFrame(runtime.loop.get(), nowSec, targetSec, intervalSec);
}

// a one/game world drawn on the page's WebGPU device into its node's canvas each surface frame. no native
// recognizer reads the canvas's touches, so the page forwards its pointer events
JSValueRef startWorldRenderer(JSContextRef context, JSObjectRef, JSObjectRef, size_t count, const JSValueRef args[],
    JSValueRef* exception) {
  uint32_t width, height;
  const auto node = count && JSValueIsNumber(context, args[0])
      ? static_cast<peach_node>(JSValueToNumber(context, args[0], nullptr)) : 0;
  if (!node || peach_node_canvas_size(runtime.core, node, &width, &height) != PEACH_OK)
    return peach::world::jsc::failure(context, exception, PEACH_E_STATE);
  runtime.gpu.canvas(node);
  if (runtime.activity) runtime.env->CallVoidMethod(runtime.activity, runtime.configureGPU, static_cast<jlong>(node));
  peach::world::PlayerHost host{runtime.context,
      [](peach_node node, const wgpu::Device& device, uint32_t width, uint32_t height) {
        auto& target = runtime.worldTargets[node];
        if (!target || target.GetWidth() != width || target.GetHeight() != height) {
          wgpu::TextureDescriptor descriptor;
          descriptor.size = {width, height, 1};
          // the format the page's navigator.gpu.getPreferredCanvasFormat() names
          descriptor.format = wgpu::TextureFormat::BGRA8Unorm;
          descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
          target = device.CreateTexture(&descriptor);
        }
        return target;
      },
      [](peach_node node, const wgpu::Device& device, const wgpu::Texture& texture) {
        runtime.gpu.present(node, device, texture, true);
      },
      [](peach_node node, uint32_t, bool detach) {
        if (detach) runtime.worldTargets.erase(node);
        else runtime.requestFrame(host::kFramePaint);
      },
      [](JSObjectRef callback) {
        runtime.postHostTask([callback] {
          JSValueRef error = nullptr;
          JSObjectCallAsFunction(runtime.context, callback, nullptr, 0, nullptr, &error);
          JSValueUnprotect(runtime.context, callback);
          if (error) runtime.reportException(error);
          host::loopRuntimeTurn(runtime.loop.get());
        });
      },
      true};
  uint32_t id = 0;
  return peach::world::startPlayer(context, count, args, std::move(host), id, exception);
}
}

extern "C" __attribute__((visibility("default"))) void peach_android_set_nitro(
    const peach_android_nitro* hooks) {
  nitroHooks = hooks;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_attach(
    JNIEnv* env, jobject activity, jfloat width, jfloat height, jfloat windowHeight, jfloat density,
    jfloat top, jfloat right, jfloat bottom, jfloat left, jboolean dark, jfloat fontScale,
    jboolean hasHingeSensor, jfloat hingeAngle, jboolean resumed, jboolean focused,
    jboolean reducedMotion, jboolean highContrast, jstring cacheDirectory) {
  runtime.env = env;
  const bool activityChanged = !env->IsSameObject(runtime.activity, activity);
  if (activityChanged) {
    const char* directory = env->GetStringUTFChars(cacheDirectory, nullptr);
    if (!directory) return;
    runtime.gpu.setCacheDirectory(directory);
    env->ReleaseStringUTFChars(cacheDirectory, directory);
    const std::unique_lock lock(runtime.hostTaskMutex);
    if (runtime.activity) env->DeleteGlobalRef(runtime.activity);
    runtime.activity = env->NewGlobalRef(activity);
    env->GetJavaVM(&runtime.vm);
    const auto type = env->GetObjectClass(activity);
    if (!runtime.assets) {
      const auto assets = env->CallObjectMethod(activity,
          env->GetMethodID(type, "getAssets", "()Landroid/content/res/AssetManager;"));
      runtime.assets = env->NewGlobalRef(assets);
      env->DeleteLocalRef(assets);
      peach_core_impl::useAndroidAssets(AAssetManager_fromJava(env, runtime.assets));
    }
    runtime.scheduleDisplay = env->GetMethodID(type, "scheduleDisplay", "(D)V");
    runtime.stepFrameScroll = env->GetMethodID(type, "stepFrameScroll", "()Z");
    runtime.finishDisplayFrame = env->GetMethodID(type, "finishDisplayFrame", "(D)Z");
    runtime.configureGPU = env->GetMethodID(type, "configureGPU", "(J)V");
    runtime.isShaderVisible = env->GetMethodID(type, "isShaderVisible", "(J)Z");
    runtime.frameQueued = env->GetMethodID(type, "frameQueued", "(J)V");
    runtime.scheduleShaders = env->GetMethodID(type, "scheduleShaders", "()V");
    runtime.captureSkinRipple = env->GetMethodID(type, "captureSkinRipple", "(Ljava/lang/String;D)V");
    runtime.captureElement = env->GetMethodID(type, "captureElement", "(IJZDDDDD)V");
    runtime.embeddedAssetURL = env->GetMethodID(type, "embeddedAssetURL", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
    runtime.isFontLoaded = env->GetMethodID(type, "isFontLoaded", "(Ljava/lang/String;)Z");
    runtime.publish = env->GetMethodID(type, "publish", "(JI[JZ)V");
    runtime.platformAttachments = env->GetMethodID(type, "platformAttachments", "(Z)[J");
    runtime.pagerPageOffset = env->GetMethodID(type, "pagerPageOffset", "(J)[D");
    runtime.measureWindow = env->GetMethodID(type, "measureWindow", "(J)[D");
    runtime.scheduleMeasurements = env->GetMethodID(type, "scheduleMeasurements", "()V");
    runtime.loadImage = env->GetMethodID(type, "loadImage", "(ILjava/lang/String;)V");
    runtime.requestImage = env->GetMethodID(type, "requestImage", "(ILjava/lang/String;Ljava/lang/String;Z)V");
#ifdef PEACH_ANDROID_DRAWING
    runtime.configureDrawing = env->GetMethodID(type, "configureDrawing", "(JZ)V");
    runtime.invalidateDrawing = env->GetMethodID(type, "invalidateDrawing", "(J)V");
#endif
    runtime.abortImageRequest = env->GetMethodID(type, "abortImageRequest", "(I)V");
    runtime.isImageCached = env->GetMethodID(type, "isImageCached", "(Ljava/lang/String;)Z");
    runtime.prefetchImage = env->GetMethodID(type, "prefetchImage", "(Ljava/lang/String;)V");
    runtime.initialURL = env->GetMethodID(type, "initialURL", "()Ljava/lang/String;");
    runtime.handleIntent = env->GetMethodID(type, "handleIntent", "(ILjava/lang/String;)Z");
    runtime.openFile = env->GetMethodID(type, "openFile",
        "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
    runtime.showSystemButton = env->GetMethodID(type, "showSystemButton", "(JI)V");
    runtime.materialColor = env->GetMethodID(type, "materialColor", "(Ljava/lang/String;ZZ)Ljava/lang/String;");
    runtime.speechCapability = env->GetMethodID(type, "speechCapability", "(Z)I");
    runtime.motionAvailability = env->GetMethodID(type, "motionAvailability", "()I");
    runtime.localAuthenticationStatus = env->GetMethodID(type, "localAuthenticationStatus", "()Ljava/lang/String;");
    runtime.authenticateLocally = env->GetMethodID(type, "authenticateLocally", "(Ljava/lang/String;)Z");
    runtime.passkeysAvailable = env->GetMethodID(type, "passkeysAvailable", "()Z");
    runtime.performPasskey = env->GetMethodID(type, "performPasskey", "(ZLjava/lang/String;)Z");
    runtime.notificationsCommand = env->GetMethodID(type, "notificationsCommand",
        "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
    runtime.requestNotificationPermission = env->GetMethodID(type, "requestNotificationPermission", "()Z");
    runtime.notificationsPushEnabled = env->GetMethodID(type, "notificationsPushEnabled", "()Z");
    runtime.setBackEnabled = env->GetMethodID(type, "setBackEnabled", "(Z)V");
    runtime.defaultBack = env->GetMethodID(type, "defaultBack", "()V");
    runtime.commandRole = env->GetMethodID(type, "commandRole", "(Ljava/lang/String;Z)Z");
    runtime.setCommandKeysEnabled = env->GetMethodID(type, "setCommandKeysEnabled", "(Z)V");
    runtime.copySelection = env->GetMethodID(type, "copySelection", "(Ljava/lang/String;)V");
    runtime.showAlert = env->GetMethodID(type, "showAlert",
        "(ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;Z)Z");
    runtime.showShare = env->GetMethodID(type, "showShare",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z");
    runtime.showAndroidMenu = env->GetMethodID(type, "showAndroidMenu",
        "(JI[BI)Ljava/lang/String;");
    runtime.configureMenuTrigger = env->GetMethodID(type, "configureMenuTrigger", "(JJI)V");
    runtime.androidHapticFeedback = env->GetMethodID(type, "androidHapticFeedback", "(Ljava/lang/String;)V");
    runtime.androidKeyboardFocus = env->GetMethodID(type, "androidKeyboardFocus", "(Z)V");
    runtime.virtualKeyboardVisibility = env->GetMethodID(type, "virtualKeyboardVisibility", "(Z)V");
    runtime.configureInput = env->GetMethodID(type, "configureInput", "(JLjava/lang/String;)V");
    runtime.configureDateInput = env->GetMethodID(type, "configureDateInput", "(J[B)V");
    runtime.configureRangeInput = env->GetMethodID(type, "configureRangeInput", "(J[B)V");
    runtime.configureCheckable = env->GetMethodID(type, "configureCheckable", "(J[B)V");
    runtime.configureSelect = env->GetMethodID(type, "configureSelect", "(J[B)V");
    runtime.commandInput = env->GetMethodID(type, "commandInput", "(JLjava/lang/String;Ljava/lang/String;)V");
    runtime.releaseInput = env->GetMethodID(type, "releaseInput", "(J)V");
    runtime.configureKeyboardGesture = env->GetMethodID(type, "configureKeyboardGesture", "(JZZZZD)V");
    runtime.configureScroll = env->GetMethodID(type, "configureScroll", "(JIDD[D)V");
    runtime.commandScroll = env->GetMethodID(type, "commandScroll", "(JIDDZ)V");
    runtime.gestureScrollFind = env->GetMethodID(type, "gestureScrollFind", "(JI)I");
    runtime.gestureScrollOffset = env->GetMethodID(type, "gestureScrollOffset", "(I)[D");
    runtime.gestureScrollHold = env->GetMethodID(type, "gestureScrollHold", "(IZDZD)V");
    runtime.gestureScrollRelease = env->GetMethodID(type, "gestureScrollRelease", "(I)V");
    runtime.configureRefresh = env->GetMethodID(type, "configureRefresh", "(J[B)V");
    runtime.configureProgress = env->GetMethodID(type, "configureProgress", "(J[B)V");
    runtime.switchSize = env->GetMethodID(type, "switchSize", "()[D");
    runtime.configureSwitch = env->GetMethodID(type, "configureSwitch", "(JLjava/lang/String;)V");
    runtime.configureTabs = env->GetMethodID(type, "configureTabs", "(J[B)V");
    runtime.configurePager = env->GetMethodID(type, "configurePager", "(J[B)V");
    runtime.commandPager = env->GetMethodID(type, "commandPager", "(JLjava/lang/String;Ljava/lang/String;)V");
    runtime.configureCamera = env->GetMethodID(type, "configureCamera", "(J[B)V");
    runtime.showShaderEffect = env->GetMethodID(type, "showShaderEffect", "(JJZ)V");
    runtime.applyCameraZoom = env->GetMethodID(type, "applyCameraZoom", "(JD)V");
    runtime.cameraCommand = env->GetMethodID(type, "cameraCommand", "(JLjava/lang/String;Ljava/lang/String;)V");
    runtime.configureVideo = env->GetMethodID(type, "configureVideo", "(J[B)V");
    runtime.configureMap = env->GetMethodID(type, "configureMap", "(J[B)V");
    runtime.configureScrollMarker = env->GetMethodID(type, "configureScrollMarker", "(J)V");
    runtime.configureReservedRegions = env->GetMethodID(type, "configureReservedRegions", "(J)V");
    runtime.configureSheet = env->GetMethodID(type, "configureSheet", "(J[B)V");
    runtime.configureDOMPresentation = env->GetMethodID(type, "configureDOMPresentation", "(J[B)V");
    runtime.configureTooltip = env->GetMethodID(type, "configureTooltip", "(J[B)V");
    runtime.configureSwipeRow = env->GetMethodID(type, "configureSwipeRow", "(J[B)V");
    runtime.configureStack = env->GetMethodID(type, "configureStack", "(J[J[JZ[J)V");
    runtime.configureToolbar = env->GetMethodID(type, "configureToolbar", "(J[B)V");
    runtime.configureViewFeedback = env->GetMethodID(type, "configureViewFeedback", "(JLjava/lang/String;)V");
    runtime.updateViewHotspot = env->GetMethodID(type, "updateViewHotspot", "(JDD)V");
    runtime.setViewPressed = env->GetMethodID(type, "setViewPressed", "(JZ)V");
    runtime.configureCompose = env->GetMethodID(type, "configureCompose", "(J[B)V");
    runtime.configureKotlinSource = env->GetMethodID(type, "configureKotlinSource", "(J[B)V");
    runtime.configureEffect = env->GetMethodID(type, "configureEffect", "(JLjava/lang/String;[B)V");
    runtime.configureWebView = env->GetMethodID(type, "configureWebView", "(J[B)V");
    runtime.commandWebView = env->GetMethodID(type, "commandWebView", "(JLjava/lang/String;Ljava/lang/String;)V");
    runtime.statusBar = env->GetMethodID(type, "statusBar", "(ZZ)V");
    runtime.accessibilityInfo = env->GetMethodID(type, "androidAccessibilityInfo",
        "(Ljava/lang/String;DLjava/lang/String;)D");
    runtime.launchScreen = env->GetMethodID(type, "launchScreen", "(ZZ)V");
    runtime.scheduleIdleTrim = env->GetMethodID(type, "scheduleIdleTrim", "()V");
    env->DeleteLocalRef(type);
    for (const auto& [node, options] : runtime.scrollOptions)
      runtime.publishScrollOptions(node, &options);
    runtime.gpu.forEachCanvas([&](peach_node node) {
      env->CallVoidMethod(activity, runtime.configureGPU, static_cast<jlong>(node));
    });
#ifdef PEACH_ANDROID_DRAWING
    if (runtime.drawing)
      for (const auto& entry : runtime.drawing->views) runtime.mountDrawing(entry.first, true);
#endif
    if (runtime.backCallback) env->CallVoidMethod(activity, runtime.setBackEnabled, JNI_TRUE);
    if (runtime.commandKeyCallback) env->CallVoidMethod(activity, runtime.setCommandKeysEnabled, JNI_TRUE);
    if (!runtime.replayConfigurations()) {
      if (!env->ExceptionCheck())
        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"),
            "One could not restore an Android view configuration");
      return;
    }
    // the new activity's views show no button yet, and a wallpaper change brings new colors
    for (auto& [node, shown] : runtime.systemButtons) shown = 0;
    runtime.systemButtonGeneration = 0;
    if (runtime.plainSurface) runtime.readMaterialText();
    runtime.applyStatusBar();
  }
  const bool appearanceChanged = runtime.device.dark != dark;
  const bool contrastChanged = runtime.highContrast != highContrast;
  const bool windowResized = runtime.device.width != width || runtime.windowHeight != windowHeight;
  const bool textEnvironmentChanged = activityChanged || runtime.fontScale != fontScale ||
      runtime.device.scale != density;
  runtime.windowHeight = windowHeight;
  runtime.measuredHeight = height;
  const double viewportHeight = runtime.viewportHeight();
  // the root attaches on every layout pass. republishing the device repaints every surface and
  // tells js its dimensions changed, so only a changed device publishes.
  const bool metricsChanged = windowResized || appearanceChanged || contrastChanged ||
      textEnvironmentChanged || runtime.reducedMotion != reducedMotion ||
      runtime.device.height != viewportHeight || runtime.device.safe_top != top ||
      runtime.device.safe_right != right || runtime.device.safe_bottom != bottom ||
      runtime.device.safe_left != left;
  runtime.device = {PEACH_PERSONALITY_ANDROID, width, viewportHeight, density,
      top, right, bottom, left, dark};
  runtime.fontScale = fontScale;
  runtime.reducedMotion = reducedMotion;
  runtime.highContrast = highContrast;
  runtime.appState(resumed);
  runtime.appFocus(focused);
  if (!runtime.context) {
    if (!runtime.start(hasHingeSensor, hingeAngle)) {
      env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), "One runtime startup failed");
      return;
    }
  } else {
    // the root a headless runtime deferred reads initialURL itself when it starts
    const bool rootDeferred = runtime.headless;
    // a runtime a background job started opens its window: the root it deferred starts now
    if (runtime.headless) {
      runtime.headless = false;
      if (peachAndroidTextInstall(runtime.core, env, activity) != PEACH_OK) {
        if (!env->ExceptionCheck())
          env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), "One could not install Android text");
        return;
      }
      runtime.publishDeviceGlobal();
      runtime.invoke("peachAttachScene", 0, nullptr);
      host::loopRuntimeTurn(runtime.loop.get());
    }
    if (runtime.surface && metricsChanged) {
      peach_css_set_reduced_motion(runtime.core, runtime.reducedMotion);
      if (contrastChanged || activityChanged) runtime.publishMaterialColors();
      runtime.publishDevice();
      if (textEnvironmentChanged) {
        peachAndroidTextInvalidate();
        const peach_core_impl::SurfaceScope scope(runtime.core, runtime.surface);
        if (scope) peach_core_text_invalidate(runtime.core);
      }
      if (windowResized && runtime.core->keyboard[3] > 0)
        runtime.updateKeyboardFrame(runtime.core->keyboard[3], runtime.keyboardProgress);
      if (runtime.plainSurface && appearanceChanged) {
        runtime.statusBarDarkContent = !dark;
        runtime.applyStatusBar();
      }
    }
    if (runtime.nitro) nitroHooks->window(width, height);
    // the app outlived its last activity, so the link that opened this one arrives as onNewIntent's do
    if (activityChanged && !rootDeferred) {
      if (const auto url = static_cast<jstring>(env->CallObjectMethod(activity, runtime.initialURL))) {
        const JSValueRef value = jsString(env, runtime.context, url);
        env->DeleteLocalRef(url);
        runtime.invoke(runtime.linkCallback, 1, &value);
        host::loopRuntimeTurn(runtime.loop.get());
      }
    }
  }
  if (!runtime.registerRuntimeTasks())
    env->ThrowNew(env->FindClass("java/lang/IllegalStateException"),
        "One runtime could not register with the Android main looper");
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_requestDisplay(
    JNIEnv* env, jobject activity) {
  if (env->IsSameObject(runtime.activity, activity)) runtime.requestFrame(host::kFramePaint);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_frame(
    JNIEnv* env, jobject activity, jdouble time, jdouble refresh, jdouble shown) {
  if (env->IsSameObject(runtime.activity, activity)) host::loopFrame(runtime.loop.get(), time, refresh, shown);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_trimMemory(
    JNIEnv* env, jobject activity, jboolean full) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  const bool hide = full == JNI_TRUE;
  if (runtime.core && runtime.surface) {
    peach_core_gpu::trim(runtime.core, runtime.surface, hide);
    if (hide) peach_core_impl::painterPurgeTextCaches(runtime.core);
  }
  if (runtime.context) {
    if (hide) bun_embed_collect_full();
    else bun_embed_collect_idle();
  }
#ifdef M_PURGE
  if (android_get_device_api_level() >= 28) mallopt(M_PURGE, 0);
#endif
  runtime.framesSinceIdleTrim = 0;
  runtime.retiredSinceIdleTrim = 0;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_presentShaders(
    JNIEnv* env, jobject activity) {
  if (env->IsSameObject(runtime.activity, activity)) runtime.gpu.presentShaders();
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachCameraView_setFrameSource(
    JNIEnv*, jobject, jlong node, jboolean mounted) {
  runtime.gpu.cameraSource(node, mounted);
  runtime.requestFrame(host::kFramePaint);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachCameraView_clearFrame(
    JNIEnv*, jobject, jlong node, jint generation) {
  runtime.gpu.clearCameraFrame(node, uint32_t(generation));
  runtime.requestFrame(host::kFramePaint);
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachCameraView_wantsFrame(
    JNIEnv*, jobject, jlong node) {
  return runtime.gpu.wantsCameraFrame(node);
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachCameraView_publishFrame(
    JNIEnv* env, jobject, jlong node, jint generation, jobject image, jint rotation, jboolean mirrored, jobject release) {
  auto* buffer = AHardwareBuffer_fromHardwareBuffer(env, image);
  if (!buffer) return JNI_FALSE;
  auto callback = env->NewGlobalRef(release);
  if (!callback) return JNI_FALSE;
  auto releaseClass = env->GetObjectClass(release);
  const auto run = env->GetMethodID(releaseClass, "run", "()V");
  env->DeleteLocalRef(releaseClass);
  JavaVM* vm = nullptr;
  env->GetJavaVM(&vm);
  AHardwareBuffer_acquire(buffer);
  auto frame = std::shared_ptr<peach::android::GPU::CameraFrame>(new peach::android::GPU::CameraFrame{
      buffer, rotation, mirrored == JNI_TRUE, [buffer, callback, vm, run] {
        AHardwareBuffer_release(buffer);
        JNIEnv* thread = nullptr;
        const auto state = vm->GetEnv(reinterpret_cast<void**>(&thread), JNI_VERSION_1_6);
        if (state != JNI_OK && vm->AttachCurrentThread(&thread, nullptr) != JNI_OK) return;
        thread->CallVoidMethod(callback, run);
        thread->DeleteGlobalRef(callback);
        if (state == JNI_EDETACHED) vm->DetachCurrentThread();
      }});
  if (runtime.gpu.publishCameraFrame(node, uint32_t(generation), std::move(frame)))
    runtime.requestFrame(host::kFramePaint);
  return JNI_TRUE;
}

namespace {
struct CameraProcessorFrame {
  uint32_t channel, sourceWidth, sourceHeight, width, height;
  uint8_t* rgba;
};
}  // namespace

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachCameraView_beginProcessorFrame(
    JNIEnv*, jobject, jlong channel, jint sourceWidth, jint sourceHeight) {
  uint32_t width, height;
  auto* rgba = peach::frames::begin(uint32_t(channel), sourceWidth, sourceHeight, &width, &height);
  if (!rgba) return 0;
  return reinterpret_cast<jlong>(new CameraProcessorFrame{
      uint32_t(channel), uint32_t(sourceWidth), uint32_t(sourceHeight), width, height, rgba});
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachCameraView_convertProcessorFrame(
    JNIEnv* env, jobject, jlong token, jobject yBuffer, jobject uBuffer, jobject vBuffer,
    jint yStride, jint chromaStride, jint chromaStep, jint dataSpace) {
  const auto& frame = *reinterpret_cast<CameraProcessorFrame*>(token);
  const auto plane = [&](jobject buffer, jlong size) {
    return env->GetDirectBufferCapacity(buffer) >= size
        ? static_cast<const uint8_t*>(env->GetDirectBufferAddress(buffer)) : nullptr;
  };
  const jlong chromaSize = jlong((frame.sourceHeight - 1) / 2) * chromaStride +
      jlong((frame.sourceWidth - 1) / 2) * chromaStep + 1;
  const auto* yPlane = plane(yBuffer, jlong(frame.sourceHeight - 1) * yStride + frame.sourceWidth);
  const auto* uPlane = plane(uBuffer, chromaSize);
  const auto* vPlane = plane(vBuffer, chromaSize);
  if (!yPlane || !uPlane || !vPlane) return JNI_FALSE;

  int standard = dataSpace & STANDARD_MASK;
  if (standard == STANDARD_UNSPECIFIED)
    standard = frame.sourceWidth >= 1280 || frame.sourceHeight >= 720 ? STANDARD_BT709 : STANDARD_BT601_625;
  const bool limited = (dataSpace & RANGE_MASK) != RANGE_FULL;
  const double kr = standard == STANDARD_BT709 ? 0.2126 : standard == STANDARD_BT2020 ? 0.2627 : 0.299;
  const double kb = standard == STANDARD_BT709 ? 0.0722 : standard == STANDARD_BT2020 ? 0.0593 : 0.114;
  const double kg = 1 - kr - kb;
  constexpr int shift = 14;
  const double chromaScale = (1 << shift) * (limited ? 255.0 / 224 : 1);
  const int yScale = std::lround((1 << shift) * (limited ? 255.0 / 219 : 1));
  const int yOffset = limited ? 16 : 0;
  const int rv = std::lround(2 * (1 - kr) * chromaScale);
  const int bu = std::lround(2 * (1 - kb) * chromaScale);
  const int gu = std::lround(2 * kb * (1 - kb) / kg * chromaScale);
  const int gv = std::lround(2 * kr * (1 - kr) / kg * chromaScale);
  const auto component = [](int value) {
    return uint8_t(std::clamp((value + (1 << (shift - 1))) >> shift, 0, 255));
  };

  auto* rgba = frame.rgba;
  for (uint32_t y = 0; y < frame.height; y++) {
    const auto sourceY = y * frame.sourceHeight / frame.height;
    const auto* luma = yPlane + size_t(sourceY) * yStride;
    const auto* cb = uPlane + size_t(sourceY / 2) * chromaStride;
    const auto* cr = vPlane + size_t(sourceY / 2) * chromaStride;
    for (uint32_t x = 0; x < frame.width; x++) {
      const auto sourceX = x * frame.sourceWidth / frame.width;
      const auto chromaX = size_t(sourceX / 2) * chromaStep;
      const int l = (luma[sourceX] - yOffset) * yScale;
      const int u = cb[chromaX] - 128;
      const int v = cr[chromaX] - 128;
      *rgba++ = component(l + rv * v);
      *rgba++ = component(l - gu * u - gv * v);
      *rgba++ = component(l + bu * u);
      *rgba++ = 255;
    }
  }
  return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachCameraView_finishProcessorFrame(
    JNIEnv*, jobject, jlong token, jlong timestampNs, jboolean converted) {
  std::unique_ptr<CameraProcessorFrame> frame(reinterpret_cast<CameraProcessorFrame*>(token));
  peach::frames::commit(frame->channel,
      converted ? std::optional<double>(timestampNs / 1000.0) : std::nullopt);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachCameraView_closeProcessorChannel(
    JNIEnv*, jobject, jlong channel) {
  peach::frames::close(uint32_t(channel));
}

host::FrameResult Runtime::mountFrame(double time) {
  sampleValues();
  if (!surface) return {};
  const auto status = peach_mount_frame(core, surface, time);
  if (status != PEACH_OK) return {-status};
  if (const auto generation = peach_css_generation(core); generation != systemButtonGeneration) {
    systemButtonGeneration = generation;
    for (auto it = systemButtons.begin(); it != systemButtons.end();) {
      auto& [node, shown] = *it;
      if (peach_core_impl::slotOf(core, node) < 0) {
        if (shown) env->CallVoidMethod(activity, showSystemButton, jlong(node), jint(0));
        it = systemButtons.erase(it);
        continue;
      }
      ++it;
      const auto state = peach_node_system_button(core, node);
      if (state == shown) continue;
      shown = state;
      env->CallVoidMethod(activity, showSystemButton, jlong(node), jint(state));
    }
  }
  jlongArray retired = nullptr;
  if (!retiredMounts.empty()) {
    const auto count = static_cast<jsize>(retiredMounts.size());
    retiredSinceIdleTrim += static_cast<uint32_t>(count);
    retired = env->NewLongArray(count);
    if (!retired) return {-PEACH_E_NO_MEMORY};
    env->SetLongArrayRegion(retired, 0, count, retiredMounts.data());
    retiredMounts.clear();
  }
  const auto revision = projectLayers();
  if (++framesSinceIdleTrim >= 40 || retiredSinceIdleTrim >= 32)
    env->CallVoidMethod(activity, scheduleIdleTrim);
  env->CallVoidMethod(activity, publish, reinterpret_cast<jlong>(core), surface, retired,
      static_cast<jboolean>(revision != 0));
  if (retired) env->DeleteLocalRef(retired);
  if (env->ExceptionCheck()) return {-PEACH_E_INVALID};
  if (const peach_core_impl::SurfaceScope scope(core, surface); scope && core->active->drawnEffects) prepareDrawn();
  for (auto it = cameraZooms.begin(); it != cameraZooms.end();) {
    auto& [node, zoom] = *it;
    if (peach_core_impl::slotOf(core, node) < 0) {
      it = cameraZooms.erase(it);
      continue;
    }
    ++it;
    peach_value_data value{};
    if (peach_value_get(core, zoom.value, &value) != PEACH_OK || value.kind != PEACH_VALUE_NUMBER ||
        !std::isfinite(value.number[0])) continue;
    const double next = std::clamp(value.number[0], 0.0, 1.0);
    if (next == zoom.applied) continue;
    zoom.applied = next;
    env->CallVoidMethod(activity, applyCameraZoom, jlong(node), next);
  }
  if (revision && gpu.canPresentDrawn()) {
    gpu.finishDrawn();
    const peach_core_impl::SurfaceScope scope(core, surface);
    if (scope && peach_core_impl::painterFrame(core, time) == PEACH_OK)
      gpu.presentDrawn(core, surface);
  }
  if (gpuAPI) PeachWebGPUPresentLayerFrames(context);
  const double motion = host::loopMotionTime(loop.get(), time);
  const bool shaderAnimating = gpu.draw(core, motion, [this](peach_node node) {
    return env->CallBooleanMethod(activity, isShaderVisible, static_cast<jlong>(node))
        == JNI_TRUE;
  }, [this](peach_node node, peach_node ancestor) {
    for (int slot = peach_core_impl::slotOf(core, node); slot >= 0;
         slot = core->table->integers(slot)[peach_scene::kParent])
      if (core->table->handle(slot) == ancestor) return true;
    return false;
  }, [this](peach_node shader, peach_node camera, bool shown) {
    env->CallVoidMethod(activity, showShaderEffect, jlong(shader), jlong(camera), jboolean(shown));
  }, [this] { requestFrame(host::kFramePaint); });
  if (gpu.hasShaderFrames()) {
    gpu.startShaders(now(nullptr) - time, peach::currentFrameRefreshIntervalMs());
    env->CallVoidMethod(activity, scheduleShaders);
  }
  if (!pendingMeasurements.empty()) {
    if (mountedMeasurements.empty())
      env->CallVoidMethod(activity, scheduleMeasurements);
    mountedMeasurements.insert(mountedMeasurements.end(),
        pendingMeasurements.begin(), pendingMeasurements.end());
    pendingMeasurements.clear();
  }
  updateSafeAreas();
  updateVirtualViews();
  const bool overlayAnimating = env->CallBooleanMethod(activity, finishDisplayFrame, motion) == JNI_TRUE;
  const bool worldsAnimating = peach::world::playerFrames(time);
  double next = NAN;
  peach_mount_next_frame(core, surface, time, &next);
  if (peach_value_take_changed(core, 0) || scrolling || overlayAnimating || shaderAnimating || worldsAnimating)
    next = time;
  return {status, next, peach_core_pending_events(core) != 0};
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachHost_runRuntimeTasks(JNIEnv*, jclass) {
  if (runtime.context) runtime.runRuntimeTasks();
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachHost_prefault(JNIEnv*, jclass) {
  struct Target { const char* name; size_t limit; };
  // startup.order and bun-startup.order place cold-start code at the front of .text;
  // touching those pages on OneStart moves minor page faults off the main thread
  static constexpr Target targets[] = {
    {"libbun.so", 2u * 1024 * 1024},
    {"libpeach.so", 1536u * 1024},
  };
  dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void*) -> int {
    if (!info->dlpi_name) return 0;
    size_t limit = 0;
    for (const auto& target : targets)
      if (std::strstr(info->dlpi_name, target.name)) { limit = target.limit; break; }
    if (!limit) return 0;
    for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
      const auto& ph = info->dlpi_phdr[i];
      if (ph.p_type != PT_LOAD || !(ph.p_flags & PF_X)) continue;
      const auto* base = reinterpret_cast<const volatile uint8_t*>(info->dlpi_addr + ph.p_vaddr);
      const size_t bytes = std::min<size_t>(ph.p_memsz, limit);
      uint8_t sink = 0;
      for (size_t off = 0; off < bytes; off += 4096) sink ^= base[off];
      (void)sink;
      break;
    }
    return 0;
  }, nullptr);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachHost_bind(JNIEnv* env, jobject host) {
  env->GetJavaVM(&runtime.vm);
  runtime.host = env->NewGlobalRef(host);
  const auto type = env->GetObjectClass(host);
  runtime.scheduleRuntimeTimer = env->GetMethodID(type, "scheduleRuntimeTimer", "(D)V");
  runtime.callNativeSource = env->GetMethodID(type, "callNativeSource", "(ILjava/lang/String;)Z");
  runtime.serviceSync = env->GetMethodID(type, "serviceSync",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
  runtime.appInfo = env->GetMethodID(type, "appInfo", "()[Ljava/lang/String;");
  runtime.androidStorage = env->GetMethodID(type, "androidStorage",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
#ifdef PEACH_ANDROID_SQLITE
  runtime.sqlitePaths = env->GetMethodID(type, "sqlitePaths", "()[Ljava/lang/String;");
#endif
  env->DeleteLocalRef(type);
}

// runs the app's program with no window, as iOS does for a background launch: the
// native setup file defines its handlers, and the root waits for an activity
extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachHost_startHeadless(
    JNIEnv* env, jobject, jboolean dark) {
  if (runtime.context) return JNI_TRUE;
  runtime.env = env;
  runtime.headless = true;
  runtime.windowHeight = runtime.measuredHeight = 1;
  runtime.device = {PEACH_PERSONALITY_ANDROID, 1, 1, 1, 0, 0, 0, 0, static_cast<bool>(dark)};
  if (!runtime.start(false, 0) || !runtime.registerRuntimeTasks()) {
    __android_log_write(ANDROID_LOG_ERROR, "One", "the headless One runtime did not start");
    return JNI_FALSE;
  }
  return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverLink(
    JNIEnv* env, jobject, jstring url) {
  const JSValueRef value = jsString(env, runtime.context, url);
  runtime.invoke(runtime.linkCallback, 1, &value);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverBack(
    JNIEnv*, jobject) {
  runtime.invoke(runtime.backCallback, 0, nullptr);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_deliverCommandKey(
    JNIEnv* env, jobject, jstring key, jint modifiers) {
  auto context = runtime.context;
  if (!context || !runtime.commandKeyCallback) return false;
  peach::JscApiLock lock(context);
  const JSValueRef args[] = {jsString(env, context, key), runtime.number(modifiers)};
  const auto result = runtime.invoke(runtime.commandKeyCallback, 2, args);
  const bool handled = result && JSValueToBoolean(context, result);
  if (handled) runtime.requestFrame(host::kFrameInput);
  return handled;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_deliverKey(
    JNIEnv* env, jobject activity, jint action, jstring key, jstring code, jint modifiers,
    jboolean repeat, jboolean composing, jlong time) {
  const auto context = runtime.context;
  if (!context || !runtime.surface) return false;
  peach::JscApiLock lock(context);
  const auto name = string(context, jsString(env, context, key));
  const auto location = string(context, jsString(env, context, code));
  const peach_key_event event{action == 0 ? PEACH_KEY_DOWN : PEACH_KEY_UP,
      static_cast<uint32_t>(modifiers) | PEACH_KEY_HOST_TEXT, repeat, composing, name.data(), name.size(),
      location.data(), location.size(), static_cast<double>(time)};
  uint32_t handled = 0;
  runtime.focusRan = false;
  if (peach_input_key(runtime.core, runtime.surface, &event, &handled) != PEACH_OK) return false;
  host::loopRuntimeTurn(runtime.loop.get());
  if (runtime.focusRan) runtime.requestFrame(host::kFrameInput);
  return handled != 0;
}

namespace {
std::vector<jchar> javaUtf16(JNIEnv* env, jstring value) {
  const jsize length = value ? env->GetStringLength(value) : 0;
  std::vector<jchar> text(length);
  if (length) env->GetStringRegion(value, 0, length, text.data());
  return text;
}

void wakeAfterText(JNIEnv* env) {
  host::loopRuntimeTurn(runtime.loop.get());
  runtime.requestFrame(host::kFramePaint);
}
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachEditText_preventPaste(
    JNIEnv* env, jclass, jlong node, jstring payload) {
  if (!runtime.context || !runtime.core) return false;
  peach::JscApiLock lock(runtime.context);
  const JSValueRef args[] = {
    text(runtime.context, std::to_string(static_cast<peach_node>(node))),
    text(runtime.context, "paste"), jsString(env, runtime.context, payload),
  };
  auto result = runtime.invoke("peachTextInputEvent", 3, args);
  bool prevented = result && JSValueToBoolean(runtime.context, result);
  wakeAfterText(env);
  return prevented;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachEditText_domWillEdit(
    JNIEnv* env, jclass, jlong node, jint start, jint end, jint kind, jstring data) {
  if (!runtime.context || !runtime.core) return true;
  peach::JscApiLock lock(runtime.context);
  const auto text = javaUtf16(env, data);
  const auto allowed = peach_dom_text_will_edit(runtime.core, static_cast<peach_node>(node),
      static_cast<uint32_t>(start), static_cast<uint32_t>(end),
      static_cast<peach_dom_edit_kind>(kind), text.data(), text.size());
  wakeAfterText(env);
  return allowed != 0;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachEditText_domDidEdit(
    JNIEnv* env, jclass, jlong node, jstring value, jint start, jint end, jint kind, jstring data) {
  if (!runtime.context || !runtime.core) return;
  peach::JscApiLock lock(runtime.context);
  const auto current = javaUtf16(env, value);
  const auto text = javaUtf16(env, data);
  peach_dom_text_did_edit(runtime.core, static_cast<peach_node>(node), current.data(),
      current.size(), static_cast<uint32_t>(start), static_cast<uint32_t>(end),
      static_cast<peach_dom_edit_kind>(kind), text.data(), text.size());
  wakeAfterText(env);
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachEditText_domComposition(
    JNIEnv* env, jclass, jlong node, jint phase, jstring data) {
  if (!runtime.context || !runtime.core) return true;
  peach::JscApiLock lock(runtime.context);
  const auto text = javaUtf16(env, data);
  const auto allowed = peach_dom_text_composition(runtime.core, static_cast<peach_node>(node),
      static_cast<peach_dom_edit_kind>(phase), text.data(), text.size());
  wakeAfterText(env);
  return allowed != 0;
}

extern "C" JNIEXPORT jstring JNICALL Java_dev_peach_core_PeachActivity_commandShortcuts(
    JNIEnv* env, jobject) {
  auto context = runtime.context;
  if (!context) return nullptr;
  peach::JscApiLock lock(context);
  const auto result = runtime.invoke("peachCommandShortcuts", 0, nullptr);
  if (!result) return nullptr;
  const auto json = JSValueCreateJSONString(context, result, 0, nullptr);
  if (!json) return nullptr;
  const auto value = env->NewString(JSStringGetCharactersPtr(json), JSStringGetLength(json));
  JSStringRelease(json);
  return value;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_commandStateChanged(
    JNIEnv* env, jobject activity) {
  if (!runtime.context) return;
  peach::JscApiLock lock(runtime.context);
  runtime.invoke("peachCommandStateChanged", 0, nullptr);
  runtime.requestFrame(host::kFrameInput);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverAlert(
    JNIEnv*, jobject, jint id, jint selection) {
  const auto callback = runtime.alerts.extract(id);
  if (callback.empty()) return;
  const bool dismissed = selection == std::numeric_limits<jint>::min();
  const JSValueRef args[] = {
    text(runtime.context, dismissed ? "dismissed" : "buttonClicked"),
    dismissed ? JSValueMakeUndefined(runtime.context) : runtime.number(selection),
  };
  runtime.invoke(callback.mapped(), 2, args);
  JSValueUnprotect(runtime.context, callback.mapped());
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverLocalAuthentication(
    JNIEnv* env, jobject activity, jboolean success, jstring code, jstring message) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  peach::JscApiLock lock(runtime.context);
  runtime.finishLocalAuthentication(success, jsString(env, runtime.context, code),
      jsString(env, runtime.context, message));
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverPasskey(
    JNIEnv* env, jobject activity, jstring credential, jstring failure) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  const auto context = runtime.context;
  peach::JscApiLock lock(context);
  runtime.finishPasskey(jsString(env, context, credential), jsString(env, context, failure));
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_deliverNotificationEvent(
    JNIEnv* env, jobject activity, jstring json) {
  if (!env->IsSameObject(runtime.activity, activity) || !runtime.notificationListener) return JNI_FALSE;
  const auto context = runtime.context;
  peach::JscApiLock lock(context);
  const auto event = jsJson(env, context, json);
  if (!event) return JNI_FALSE;
  runtime.invoke(runtime.notificationListener, 1, &event);
  return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverAndroidMenu(
    JNIEnv* env, jobject, jint request, jstring type, jstring id, jboolean value, jint index) {
  const auto context = runtime.context;
  const auto null = JSValueMakeNull(context);
  const JSValueRef args[] = {
    runtime.number(request),
    type ? jsString(env, context, type) : null,
    id ? jsString(env, context, id) : null,
    JSValueMakeBoolean(context, value),
    runtime.number(index),
  };
  runtime.invoke("peachAndroidMenuFinished", 5, args);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT jfloatArray JNICALL Java_dev_peach_core_PeachActivity_selectionHandles(
    JNIEnv* env, jobject, jfloat density) {
  peach_rect first{}, last{};
  const auto visible = peach_selection_handles(runtime.core, runtime.surface, &first, &last);
  if (!visible) return nullptr;
  jfloat bounds[8]{};
  const auto write = [density, &bounds](int at, const peach_rect& box) {
    bounds[at] = box.x * density;
    bounds[at + 1] = box.y * density;
    bounds[at + 2] = box.width * density;
    bounds[at + 3] = box.height * density;
  };
  if (visible & 1) write(0, first);
  if (visible & 2) write(4, last);
  auto result = env->NewFloatArray(8);
  if (result) env->SetFloatArrayRegion(result, 0, 8, bounds);
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_selectionDragging(JNIEnv*, jobject) {
  return peach_selection_dragging(runtime.core, runtime.surface) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_copyDocumentSelection(JNIEnv*, jobject) {
  return peach_selection_copy(runtime.core, runtime.surface) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_selectAllDocumentText(JNIEnv*, jobject) {
  if (!peach_selection_io(runtime.core, runtime.surface, 3, nullptr, 0, nullptr, 0)) return JNI_FALSE;
  runtime.requestFrame(host::kFrameInput);
  return JNI_TRUE;
}

extern "C" JNIEXPORT jbyteArray JNICALL Java_dev_peach_core_PeachActivity_documentSelectionText(
    JNIEnv* env, jobject) {
  const auto length = peach_selection_io(runtime.core, runtime.surface, 2, nullptr, 0, nullptr, 0);
  if (!length) return nullptr;
  std::vector<uint8_t> bytes(length);
  peach_selection_io(runtime.core, runtime.surface, 2, nullptr, 0, bytes.data(), length);
  auto result = env->NewByteArray(length);
  if (result) env->SetByteArrayRegion(result, 0, length, reinterpret_cast<const jbyte*>(bytes.data()));
  return result;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverTouches(
    JNIEnv* env, jobject, jlong root, jint phase, jint changed, jfloatArray samples, jdouble time) {
  if (!runtime.surface) return;
  const auto count = env->GetArrayLength(samples) / 3;
  std::vector<peach_pointer_point> points(count);
  const auto data = env->GetFloatArrayElements(samples, nullptr);
  if (!data) return;
  for (jsize index = 0; index < count; index++) {
    const auto point = data + index * 3;
    points[index] = {static_cast<uint32_t>(point[0]),
        static_cast<uint32_t>(changed >= 0 && index != changed), point[1], point[2]};
  }
  env->ReleaseFloatArrayElements(samples, data, JNI_ABORT);
  const auto previous = peach_focus_current(runtime.core, runtime.surface, nullptr);
  peach_mount_input_pointers_in_root(runtime.core, runtime.surface, root, static_cast<peach_pointer_phase>(phase),
      points.data(), points.size(), time);
  if (previous != peach_focus_current(runtime.core, runtime.surface, nullptr))
    runtime.invoke("peachCommandStateChanged", 0, nullptr);
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_cancelScrollTouches(
    JNIEnv*, jobject, jlong node) {
  const peach_core_impl::SurfaceScope scope(runtime.core, runtime.surface);
  if (!scope) return JNI_FALSE;
  const int slot = peach_core_impl::slotOf(runtime.core, static_cast<peach_node>(node));
  if (slot < 0) return JNI_FALSE;
  runtime.core->active->input->cancel_scroll_touches(slot, now(nullptr));
  return runtime.core->active->input->has_simultaneous_scroll_recognizer(slot) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachActivity_hitTestInput(
    JNIEnv*, jobject, jlong root, jfloat x, jfloat y) {
  return static_cast<jlong>(peach_mount_hit_test_in_root(runtime.core, runtime.surface, root, x, y));
}

extern "C" JNIEXPORT jlongArray JNICALL Java_dev_peach_core_PeachActivity_menuHitPath(
    JNIEnv* env, jobject, jlong root, jfloat x, jfloat y) {
  auto* core = runtime.core;
  const auto hit = peach_mount_hit_test_in_root(core, runtime.surface, root, x, y);
  std::vector<jlong> path;
  for (int slot = peach_core_impl::slotOf(core, hit); slot >= 0;
       slot = core->table->integers(slot)[peach_scene::kParent]) {
    const auto node = static_cast<jlong>(core->table->handle(slot));
    path.push_back(node);
    if (node == root) break;
  }
  const auto size = static_cast<jsize>(path.size());
  const auto result = env->NewLongArray(size);
  if (result && size) env->SetLongArrayRegion(result, 0, size, path.data());
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_nativeGestureBlocked(
    JNIEnv* env, jobject activity, jlong node) {
  return env->IsSameObject(runtime.activity, activity) &&
      peach_mount_native_gesture_blocked(runtime.core, static_cast<peach_node>(node));
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_allowsScrollPan(
    JNIEnv*, jobject, jlong node, jfloat dx, jfloat dy, jboolean canScroll) {
  const peach_core_impl::SurfaceScope scope(runtime.core, runtime.surface);
  if (!scope) return JNI_FALSE;
  const int slot = peach_core_impl::slotOf(runtime.core, static_cast<peach_node>(node));
  const auto direction = peach::input::touch_action::pan_direction(dx, dy);
  return slot >= 0 && runtime.core->active->input->allows_scroll_pan(slot, direction, canScroll);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_reportScroll(
    JNIEnv* env, jobject activity, jlong node, jint phase, jdouble x, jdouble y,
    jdouble vx, jdouble vy, jdouble time, jint scrollSource) {
  if (!runtime.surface) return;
  const auto handle = static_cast<peach_node>(node);
  auto source = scrollSource == 2 ? PEACH_SCROLL_LAYOUT
      : scrollSource == 1 ? PEACH_SCROLL_USER : PEACH_SCROLL_PROGRAMMATIC;
  {
    const peach_core_impl::SurfaceScope scope(runtime.core, runtime.surface);
    const int slot = scope ? peach_core_impl::slotOf(runtime.core, handle) : -1;
    x -= peach_core_impl::hostedCssScrollOrigin(runtime.core, slot);
    // a css scroller's view reports only what the reader moved
    if (source != PEACH_SCROLL_LAYOUT && peach_core_impl::hostedCssScrollAxis(runtime.core, slot) >= 0)
      source = PEACH_SCROLL_USER;
  }
  peach_scroll_report(runtime.core, runtime.surface, handle,
      static_cast<peach_scroll_phase>(phase), x, y, vx, vy, time, source);
  runtime.requestFrame(host::kFrameScroll);
  static bool publishingScroll = false;
  if (!publishingScroll && peach_core_impl::valuesObserveScroll(runtime.core, handle)) {
    publishingScroll = true;
    env->CallVoidMethod(activity, runtime.publish, reinterpret_cast<jlong>(runtime.core), runtime.surface,
        nullptr, static_cast<jboolean>(runtime.drawnRevision != 0));
    publishingScroll = false;
  }
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_scrollSeek(
    JNIEnv* env, jobject activity, jlong node, jdouble velocity) {
  if (runtime.surface && env->IsSameObject(runtime.activity, activity))
    peach_list_scroll_seek(runtime.core, static_cast<peach_node>(node), velocity);
}

extern "C" JNIEXPORT jint JNICALL Java_dev_peach_core_PeachActivity_scrollSeekFrame(
    JNIEnv* env, jobject activity, jlong node, jdouble end, jdoubleArray place) {
  if (!runtime.surface || !env->IsSameObject(runtime.activity, activity)) return 0;
  jdouble position;
  env->GetDoubleArrayRegion(place, 0, 1, &position);
  const int state = peach_list_scroll_seek_frame(runtime.core, static_cast<peach_node>(node), end, &position);
  if (state) env->SetDoubleArrayRegion(place, 0, 1, &position);
  return state;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_scrollSeekStop(
    JNIEnv* env, jobject activity, jlong node) {
  if (runtime.surface && env->IsSameObject(runtime.activity, activity))
    peach_list_scroll_seek_stop(runtime.core, static_cast<peach_node>(node));
}

// where css snapping rests a scroll that would stop at `rest`
extern "C" JNIEXPORT jdouble JNICALL Java_dev_peach_core_PeachActivity_cssScrollRest(
    JNIEnv*, jobject, jlong node, jboolean horizontal, jdouble rest, jdouble from) {
  const peach_core_impl::SurfaceScope scope(runtime.core, runtime.surface);
  const auto handle = static_cast<peach_node>(node);
  const int slot = scope ? peach_core_impl::slotOf(runtime.core, handle) : -1;
  if (slot < 0) return rest;
  const double origin = horizontal ? peach_core_impl::hostedCssScrollOrigin(runtime.core, slot) : 0;
  const auto* d = runtime.core->table->doubles(slot);
  double x = horizontal ? rest - origin : d[peach_scene::kScrollX];
  double y = horizontal ? d[peach_scene::kScrollY] : rest;
  peach_core_impl::cssScrollTarget(runtime.core, handle, horizontal ? 1 : 2, x, y, from - origin, from);
  return horizontal ? x + origin : y;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_scrollJoinsEnd(
    JNIEnv* env, jobject activity, jlong node, jdouble rest, jdouble travel) {
  return runtime.surface && env->IsSameObject(runtime.activity, activity) &&
      peach_list_scroll_joins_end(runtime.core, static_cast<peach_node>(node), rest, travel);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_reportHinge(
    JNIEnv*, jobject, jfloat angle) {
  if (runtime.nitro) {
    nitroHooks->hinge(angle);
    host::loopRuntimeTurn(runtime.loop.get());
  }
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_reportAppState(
    JNIEnv* env, jobject activity, jboolean resumed) {
  if (env->IsSameObject(runtime.activity, activity)) runtime.appState(resumed);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_reportAppFocus(
    JNIEnv* env, jobject activity, jboolean focused) {
  if (env->IsSameObject(runtime.activity, activity)) runtime.appFocus(focused);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_reportAccessibilityState(
    JNIEnv* env, jobject activity, jstring event, jboolean enabled) {
  if (!env->IsSameObject(runtime.activity, activity) || !runtime.context) return;
  const auto context = runtime.context;
  peach::JscApiLock lock(context);
  const auto name = string(context, jsString(env, context, event));
  runtime.deviceEvent(name.c_str(), JSValueMakeBoolean(context, enabled));
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_reportKeyboard(
    JNIEnv* env, jobject activity, jint phase, jfloat height, jfloat progress, jlong duration,
    jint target) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  peach::JscApiLock lock(runtime.context);
  const bool geometryChanged = phase != 0 && runtime.updateKeyboardFrame(height, progress);
  if (phase != 1) {
    runtime.layoutKeyboardHeight = height;
    runtime.resizeKeyboardViewport();
  }
  const bool notified = runtime.notifyKeyboard(phase, height, duration);
  if (runtime.keyboardControllers.empty()) {
    if (notified || geometryChanged) host::loopRuntimeTurn(runtime.loop.get());
    return;
  }
  constexpr std::array names{"onKeyboardMoveStart", "onKeyboardMove", "onKeyboardMoveEnd"};
  const auto context = runtime.context;
  const auto data = JSObjectMake(context, nullptr, nullptr);
  set(context, data, "height", runtime.number(height));
  set(context, data, "progress", runtime.number(progress));
  set(context, data, "duration", runtime.number(duration));
  set(context, data, "target", runtime.number(target));
  const auto json = JSValueCreateJSONString(context, data, 0, nullptr);
  const std::vector controllers(runtime.keyboardControllers.begin(), runtime.keyboardControllers.end());
  for (const auto node : controllers) {
    peach_rect frame{};
    if (peach_node_frame(runtime.core, node, &frame) == PEACH_E_STALE_HANDLE) {
      runtime.keyboardControllers.erase(node);
      continue;
    }
    runtime.containerEvent(node, text(context, names[phase]), JSValueMakeString(context, json));
  }
  JSStringRelease(json);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_reportReactKeyboard(
    JNIEnv* env, jobject activity, jboolean visible, jfloat x, jfloat y, jfloat width, jfloat height) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  const auto context = runtime.context;
  peach::JscApiLock lock(context);
  const auto coordinates = JSObjectMake(context, nullptr, nullptr);
  set(context, coordinates, "screenX", runtime.number(x));
  set(context, coordinates, "screenY", runtime.number(y));
  set(context, coordinates, "width", runtime.number(width));
  set(context, coordinates, "height", runtime.number(height));
  const auto event = JSObjectMake(context, nullptr, nullptr);
  set(context, event, "endCoordinates", coordinates);
  set(context, event, "easing", text(context, "keyboard"));
  set(context, event, "duration", runtime.number(0));
  runtime.deviceEvent(visible ? "keyboardDidShow" : "keyboardDidHide", event);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverInput(
    JNIEnv* env, jobject, jlong node, jstring name, jstring payload) {
  const JSValueRef args[] = {
    text(runtime.context, std::to_string(static_cast<peach_node>(node))),
    jsString(env, runtime.context, name),
    jsString(env, runtime.context, payload),
  };
  const auto event = string(runtime.context, args[1]);
  if (runtime.surface && (event == "focus" || event == "blur")) {
    const auto current = peach_focus_current(runtime.core, runtime.surface, nullptr);
    if (event == "focus" || current == static_cast<peach_node>(node)) {
      peach_focus_change change{};
      peach_focus_set(runtime.core, runtime.surface, event == "focus" ? static_cast<peach_node>(node) : 0,
          PEACH_FOCUS_ORIGIN_NATIVE, &change);
    }
  }
  runtime.invoke("peachTextInputEvent", 3, args);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverMeasurements(
    JNIEnv* env, jobject activity) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  peach::JscApiLock lock(runtime.context);
  std::vector<Measurement> ready;
  ready.swap(runtime.mountedMeasurements);
  for (const auto& [node, callback] : ready) {
    const JSValueRef frame = runtime.mountedGeometry(node);
    runtime.invoke(callback, 1, &frame);
    JSValueUnprotect(runtime.context, callback);
  }
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverContainer(
    JNIEnv* env, jobject activity, jlong node, jstring name, jstring payload) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  runtime.containerEvent(static_cast<peach_node>(node), jsString(env, runtime.context, name),
      jsString(env, runtime.context, payload));
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_detach(
    JNIEnv* env, jobject activity) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  const peach_rect hidden{};
  peach_keyboard_update(runtime.core, &hidden, 0);
  runtime.layoutKeyboardHeight = runtime.settledKeyboardHeight = runtime.keyboardProgress = 0;
  runtime.gpu.releaseWindows();
  if (runtime.context) runtime.invoke("peachAndroidNativeSourcesDetached", 0, nullptr);
  for (auto* queue : {&runtime.pendingMeasurements, &runtime.mountedMeasurements}) {
    for (const auto& measurement : *queue)
      JSValueUnprotect(runtime.context, measurement.callback);
    queue->clear();
  }
  if (!runtime.elementCaptures.empty() && runtime.context) {
    peach::JscApiLock lock(runtime.context);
    auto pending = std::move(runtime.elementCaptures);
    runtime.elementCaptures.clear();
    const JSValueRef nullVal = JSValueMakeNull(runtime.context);
    for (const auto& [_, resolve] : pending) {
      JSObjectCallAsFunction(runtime.context, resolve, nullptr, 1, &nullVal, nullptr);
      JSValueUnprotect(runtime.context, resolve);
    }
  }
  {
    const std::lock_guard lock(runtime.hostTaskMutex);
    env->DeleteGlobalRef(runtime.activity);
    runtime.activity = nullptr;
  }
  if (runtime.localAuthenticationCallback) {
    peach::JscApiLock lock(runtime.context);
    const auto null = JSValueMakeNull(runtime.context);
    runtime.finishLocalAuthentication(false, null, null);
  }
  if (runtime.passkeyResolve) {
    peach::JscApiLock lock(runtime.context);
    const auto null = JSValueMakeNull(runtime.context);
    runtime.finishPasskey(null, null);
    host::loopRuntimeTurn(runtime.loop.get());
  }
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_updateGPUSurface(
    JNIEnv* env, jobject activity, jlong node, jobject surface) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  runtime.gpu.setWindow(static_cast<peach_node>(node), surface ? ANativeWindow_fromSurface(env, surface) : nullptr);
  if (surface) runtime.requestFrame(host::kFrameInput);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_setDrawnWindow(
    JNIEnv* env, jobject activity, jlong node, jobject window, jint width, jint height) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  runtime.gpu.setDrawnWindow(node, window ? ANativeWindow_fromSurface(env, window) : nullptr,
      width, height, [] { runtime.requestFrame(host::kFramePaint); });
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachDrawnSurface_finishFrame(JNIEnv*, jclass) {
  runtime.gpu.finishDrawn();
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_retireGPUSurface(
    JNIEnv* env, jobject activity, jlong node, jobject texture) {
  const auto boundNode = env->IsSameObject(runtime.activity, activity)
      ? static_cast<peach_node>(node) : PEACH_NODE_NONE;
  const auto type = env->GetObjectClass(texture);
  const auto release = env->GetMethodID(type, "release", "()V");
  env->DeleteLocalRef(type);
  const auto retained = env->NewGlobalRef(texture);
  if (!retained) {
    if (boundNode) runtime.gpu.setWindow(boundNode, nullptr);
    return JNI_FALSE;
  }
  const auto vm = runtime.vm;
  // the texture consumer must outlive any in-flight vulkan submission.
  if (runtime.gpu.retireWindow(boundNode, [vm, retained, release] {
    JNIEnv* thread = nullptr;
    const auto state = vm->GetEnv(reinterpret_cast<void**>(&thread), JNI_VERSION_1_6);
    if (state != JNI_OK && vm->AttachCurrentThread(&thread, nullptr) != JNI_OK) return;
    thread->CallVoidMethod(retained, release);
    thread->DeleteGlobalRef(retained);
    if (state == JNI_EDETACHED) vm->DetachCurrentThread();
  })) return JNI_TRUE;
  env->DeleteGlobalRef(retained);
  return JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_prepareSkinRipple(
    JNIEnv* env, jobject activity, jobject image, jstring source) {
  if (!env->IsSameObject(runtime.activity, activity)) return JNI_FALSE;
  AndroidBitmapInfo info{};
  void* pixels = nullptr;
  if (AndroidBitmap_getInfo(env, image, &info) != ANDROID_BITMAP_RESULT_SUCCESS ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 ||
      AndroidBitmap_lockPixels(env, image, &pixels) != ANDROID_BITMAP_RESULT_SUCCESS) return JNI_FALSE;
  const char* code = env->GetStringUTFChars(source, nullptr);
  const bool prepared = code && runtime.gpu.skinRipple(code, pixels, info.width, info.height, info.stride);
  if (code) env->ReleaseStringUTFChars(source, code);
  AndroidBitmap_unlockPixels(env, image);
  return prepared;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_setSkinRippleSurface(
    JNIEnv* env, jobject activity, jobject surface) {
  if (env->IsSameObject(runtime.activity, activity))
    runtime.gpu.rippleWindow(ANativeWindow_fromSurface(env, surface));
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_drawSkinRipple(
    JNIEnv* env, jobject activity, jfloat elapsed) {
  return env->IsSameObject(runtime.activity, activity) && runtime.gpu.drawRipple(elapsed);
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_releaseSkinRipple(
    JNIEnv* env, jobject activity) {
  if (env->IsSameObject(runtime.activity, activity)) runtime.gpu.clearRipple();
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverElementCapture(
    JNIEnv* env, jobject activity, jint request, jobject image,
    jdouble x, jdouble y, jdouble width, jdouble height) {
  if (!env->IsSameObject(runtime.activity, activity) || !runtime.context) return;
  const auto found = runtime.elementCaptures.find(request);
  if (found == runtime.elementCaptures.end()) return;
  JSObjectRef resolve = found->second;
  runtime.elementCaptures.erase(found);
  peach::JscApiLock lock(runtime.context);
  auto ctx = runtime.context;
  JSValueRef settled = JSValueMakeNull(ctx);
  if (image) {
    AndroidBitmapInfo info{};
    void* pixels = nullptr;
    if (AndroidBitmap_getInfo(env, image, &info) == ANDROID_BITMAP_RESULT_SUCCESS &&
        info.format == ANDROID_BITMAP_FORMAT_RGBA_8888 && info.width > 0 && info.height > 0 &&
        AndroidBitmap_lockPixels(env, image, &pixels) == ANDROID_BITMAP_RESULT_SUCCESS) {
      const size_t rowBytes = size_t(info.width) * 4;
      std::vector<uint8_t> rgba(rowBytes * info.height);
      const auto* src = static_cast<const uint8_t*>(pixels);
      for (uint32_t row = 0; row < info.height; ++row)
        std::memcpy(rgba.data() + size_t(row) * rowBytes, src + size_t(row) * info.stride, rowBytes);
      AndroidBitmap_unlockPixels(env, image);
      JSObjectRef bitmap = PeachWebGPUMakePixelBitmap(ctx, info.width, info.height, std::move(rgba), true);
      JSObjectRef bounds = JSObjectMake(ctx, nullptr, nullptr);
      auto setNum = [&](JSObjectRef obj, const char* name, double v) {
        JSStringRef k = JSStringCreateWithUTF8CString(name);
        JSObjectSetProperty(ctx, obj, k, JSValueMakeNumber(ctx, v), kJSPropertyAttributeNone, nullptr);
        JSStringRelease(k);
      };
      setNum(bounds, "x", x);
      setNum(bounds, "y", y);
      setNum(bounds, "width", width);
      setNum(bounds, "height", height);
      JSObjectRef out = JSObjectMake(ctx, nullptr, nullptr);
      JSStringRef imageKey = JSStringCreateWithUTF8CString("image");
      JSObjectSetProperty(ctx, out, imageKey, bitmap, kJSPropertyAttributeNone, nullptr);
      JSStringRelease(imageKey);
      JSStringRef boundsKey = JSStringCreateWithUTF8CString("bounds");
      JSObjectSetProperty(ctx, out, boundsKey, bounds, kJSPropertyAttributeNone, nullptr);
      JSStringRelease(boundsKey);
      settled = out;
    }
  }
  JSObjectCallAsFunction(ctx, resolve, nullptr, 1, &settled, nullptr);
  JSValueUnprotect(ctx, resolve);
  host::loopRuntimeTurn(runtime.loop.get());
}

#ifdef PEACH_ANDROID_DRAWING
extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachDrawing_raster(
    JNIEnv* env, jclass, jlong node, jobject bitmap, jfloat density) {
  return runtime.drawing && runtime.drawing->raster(env, node, bitmap, density);
}
#endif

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachActivity_deliverImageRequest(
    JNIEnv* env, jobject activity, jint request, jint width, jint height, jstring error) {
  if (!env->IsSameObject(runtime.activity, activity)) return;
  const JSValueRef args[] = {
    runtime.number(request),
    runtime.number(width),
    runtime.number(height),
    error ? jsString(env, runtime.context, error) : JSValueMakeNull(runtime.context),
  };
  runtime.invoke("peachImageRequestFinished", 4, args);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachHost_deliverNativeSourceReply(
    JNIEnv* env, jclass, jint request, jstring result, jstring error) {
  if (!runtime.context) return;
  auto context = runtime.context;
  const JSValueRef args[] = {runtime.number(request),
      result ? jsString(env, context, result) : JSValueMakeNull(context),
      error ? jsString(env, context, error) : JSValueMakeNull(context)};
  runtime.invoke("peachAndroidNativeSourceReply", 3, args);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachHost_deliverNativeSourceEvent(
    JNIEnv* env, jclass, jstring channel, jstring payload) {
  if (!runtime.context) return;
  auto context = runtime.context;
  const JSValueRef args[] = {jsString(env, context, channel), jsString(env, context, payload)};
  runtime.invoke("peachAndroidNativeSourceEvent", 2, args);
  host::loopRuntimeTurn(runtime.loop.get());
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_registerInlineFont(
    JNIEnv* env, jobject activity, jstring family, jbyteArray data) {
  if (!env->IsSameObject(runtime.activity, activity)) return JNI_FALSE;
  const auto name = string(runtime.context, jsString(env, runtime.context, family));
  peach_atom atom = 0;
  if (name.empty() || peach_core_atom(runtime.core, name.data(), name.size(), &atom) != PEACH_OK)
    return JNI_FALSE;
  const auto size = env->GetArrayLength(data);
  const auto bytes = env->GetByteArrayElements(data, nullptr);
  if (!bytes) return JNI_FALSE;
  const auto status = peach_closure_font(runtime.core, atom, reinterpret_cast<const uint8_t*>(bytes), size);
  env->ReleaseByteArrayElements(data, bytes, JNI_ABORT);
  return status == PEACH_OK;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachActivity_imageReady(
    JNIEnv* env, jobject activity, jint image, jint width, jint height, jbyteArray encoded, jlong svg,
    jobject picture) {
  const std::unique_ptr<std::shared_ptr<peach_paint::SvgImage>> parsed(
      reinterpret_cast<std::shared_ptr<peach_paint::SvgImage>*>(svg));
  if (!env->IsSameObject(runtime.activity, activity)) return JNI_FALSE;
  const auto resource = static_cast<peach_resource>(image);
  if (auto* loading = peach_core_impl::resourceOf(runtime.core, resource);
      loading && loading->state == peach_core_impl::Resource::loading) {
    if (parsed) loading->svg = *parsed;
    if (picture) loading->hostImage.reset(env->NewGlobalRef(picture),
        [](jobject reference) { runtime.env->DeleteGlobalRef(reference); });
  }
  if (encoded) {
    const auto size = env->GetArrayLength(encoded);
    const auto bytes = env->GetByteArrayElements(encoded, nullptr);
    if (!bytes) return JNI_FALSE;
    const auto status = peach_core_resource_ready(runtime.core, resource,
        reinterpret_cast<const uint8_t*>(bytes), size);
    env->ReleaseByteArrayElements(encoded, bytes, JNI_ABORT);
    if (status != PEACH_E_INVALID) return status == PEACH_OK;
  }
  return peach_core_resource_size(runtime.core, resource, width, height, 0) == PEACH_OK;
}

extern "C" JNIEXPORT jobject JNICALL Java_dev_peach_core_PeachActivity_picture(
    JNIEnv* env, jobject activity, jint image) {
  if (!env->IsSameObject(runtime.activity, activity)) return nullptr;
  const auto* resource = peach_core_impl::resourceOf(runtime.core, static_cast<peach_resource>(image));
  return resource && resource->hostImage
      ? env->NewLocalRef(static_cast<jobject>(const_cast<void*>(resource->hostImage.get()))) : nullptr;
}
