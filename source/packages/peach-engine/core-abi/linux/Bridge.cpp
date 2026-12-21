#include "Desktop.h"
#include "PeachGI.h"
#include "VectorText.h"

#include "../core/bridge-commit.h"
#include "../core/calls.h"
#include "../core/core.h"
#include "../markdown/markdown-napi.h"
#include "../core/PeachCoreOp.h"
#include "../peach_core_closure.h"
#include "../peach_core_accessibility.h"
#include "../peach_core_focus.h"
#include "../peach_core_css.h"
#include "../peach_core_gesture.h"
#include "../peach_core_image.h"
#include "../peach_core_list.h"
#include "../peach_core_layers.h"
#include "../peach_core_leaf.h"
#include "../peach_core_mount.h"
#include "../native/NapiCoreCalls.h"
#include "../native/NapiCoreValue.h"
#include "../native/NapiDomSvg.h"
#include "../vector/path-commands.h"
#include "../vector/prop-renderer.h"
#include "../../native/core/containers/desktop_record.h"
#include "../../native/core/scene_slots.h"
#include "../../native/scene_table.h"

#include <gst/app/gstappsink.h>
#include <libsecret/secret.h>
#include <linux/input-event-codes.h>
#include <node_api.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <unordered_set>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace peach::linux_host {
namespace {

const Runtime* embeddedRuntime = nullptr;

void wakeRuntime() {
  embeddedRuntime->wakeRuntime(embeddedRuntime->user);
}

// gdk's wayland and x11 events use xkb keycodes, eight higher than evdev.
constexpr guint xkbOffset = 8;

std::string_view physicalCode(guint code) {
  static constexpr auto names = [] {
    std::array<std::string_view, KEY_MAX + 1> names{};
    names.fill("");
    for (const auto& [index, name] : std::to_array<std::pair<unsigned, std::string_view>>({
        {KEY_ESC, "Escape"}, {KEY_TAB, "Tab"}, {KEY_ENTER, "Enter"}, {KEY_SPACE, "Space"},
        {KEY_LEFTSHIFT, "ShiftLeft"}, {KEY_RIGHTSHIFT, "ShiftRight"},
        {KEY_LEFTCTRL, "ControlLeft"}, {KEY_RIGHTCTRL, "ControlRight"},
        {KEY_LEFTALT, "AltLeft"}, {KEY_RIGHTALT, "AltRight"},
        {KEY_LEFTMETA, "MetaLeft"}, {KEY_RIGHTMETA, "MetaRight"}, {KEY_COMPOSE, "ContextMenu"},
        {KEY_CAPSLOCK, "CapsLock"}, {KEY_BACKSPACE, "Backspace"}, {KEY_DELETE, "Delete"},
        {KEY_UP, "ArrowUp"}, {KEY_DOWN, "ArrowDown"}, {KEY_LEFT, "ArrowLeft"}, {KEY_RIGHT, "ArrowRight"},
        {KEY_HOME, "Home"}, {KEY_END, "End"}, {KEY_PAGEUP, "PageUp"}, {KEY_PAGEDOWN, "PageDown"}, {KEY_INSERT, "Insert"},
        {KEY_F1, "F1"}, {KEY_F2, "F2"}, {KEY_F3, "F3"}, {KEY_F4, "F4"}, {KEY_F5, "F5"}, {KEY_F6, "F6"},
        {KEY_F7, "F7"}, {KEY_F8, "F8"}, {KEY_F9, "F9"}, {KEY_F10, "F10"}, {KEY_F11, "F11"}, {KEY_F12, "F12"},
        {KEY_1, "Digit1"}, {KEY_2, "Digit2"}, {KEY_3, "Digit3"}, {KEY_4, "Digit4"}, {KEY_5, "Digit5"},
        {KEY_6, "Digit6"}, {KEY_7, "Digit7"}, {KEY_8, "Digit8"}, {KEY_9, "Digit9"}, {KEY_0, "Digit0"},
        {KEY_Q, "KeyQ"}, {KEY_W, "KeyW"}, {KEY_E, "KeyE"}, {KEY_R, "KeyR"}, {KEY_T, "KeyT"},
        {KEY_Y, "KeyY"}, {KEY_U, "KeyU"}, {KEY_I, "KeyI"}, {KEY_O, "KeyO"}, {KEY_P, "KeyP"},
        {KEY_A, "KeyA"}, {KEY_S, "KeyS"}, {KEY_D, "KeyD"}, {KEY_F, "KeyF"}, {KEY_G, "KeyG"},
        {KEY_H, "KeyH"}, {KEY_J, "KeyJ"}, {KEY_K, "KeyK"}, {KEY_L, "KeyL"},
        {KEY_Z, "KeyZ"}, {KEY_X, "KeyX"}, {KEY_C, "KeyC"}, {KEY_V, "KeyV"},
        {KEY_B, "KeyB"}, {KEY_N, "KeyN"}, {KEY_M, "KeyM"},
        {KEY_GRAVE, "Backquote"}, {KEY_MINUS, "Minus"}, {KEY_EQUAL, "Equal"},
        {KEY_LEFTBRACE, "BracketLeft"}, {KEY_RIGHTBRACE, "BracketRight"},
        {KEY_BACKSLASH, "Backslash"}, {KEY_102ND, "IntlBackslash"},
        {KEY_SEMICOLON, "Semicolon"}, {KEY_APOSTROPHE, "Quote"}, {KEY_COMMA, "Comma"},
        {KEY_DOT, "Period"}, {KEY_SLASH, "Slash"},
        {KEY_NUMLOCK, "NumLock"}, {KEY_KPENTER, "NumpadEnter"}, {KEY_KPDOT, "NumpadDecimal"},
        {KEY_KPPLUS, "NumpadAdd"}, {KEY_KPMINUS, "NumpadSubtract"},
        {KEY_KPASTERISK, "NumpadMultiply"}, {KEY_KPSLASH, "NumpadDivide"},
        {KEY_KP0, "Numpad0"}, {KEY_KP1, "Numpad1"}, {KEY_KP2, "Numpad2"}, {KEY_KP3, "Numpad3"},
        {KEY_KP4, "Numpad4"}, {KEY_KP5, "Numpad5"}, {KEY_KP6, "Numpad6"}, {KEY_KP7, "Numpad7"},
        {KEY_KP8, "Numpad8"}, {KEY_KP9, "Numpad9"},
    })) names[index] = name;
    return names;
  }();
  return code >= xkbOffset && code - xkbOffset < names.size() ? names[code - xkbOffset] : "";
}

napi_value number(napi_env env, double number) {
  napi_value value;
  napi_create_double(env, number, &value);
  return value;
}

napi_value boolean(napi_env env, bool boolean) {
  napi_value value;
  napi_get_boolean(env, boolean, &value);
  return value;
}

napi_value text(napi_env env, std::string_view string) {
  napi_value value;
  napi_create_string_utf8(env, string.data(), string.size(), &value);
  return value;
}

std::optional<std::string> optionalText(napi_env env, napi_value value) {
  size_t length = 0;
  if (!value || napi_get_value_string_utf8(env, value, nullptr, 0, &length) != napi_ok)
    return std::nullopt;
  std::string result(length, '\0');
  napi_get_value_string_utf8(env, value, result.data(), length + 1, &length);
  return result;
}

napi_value property(napi_env env, napi_value object, const char* name) {
  napi_value result = nullptr;
  if (object) napi_get_named_property(env, object, name, &result);
  return result;
}

napi_value parseJSON(napi_env env, napi_value text) {
  napi_value global, json, parse, result = nullptr;
  napi_get_global(env, &global);
  napi_get_named_property(env, global, "JSON", &json);
  napi_get_named_property(env, json, "parse", &parse);
  napi_call_function(env, json, parse, 1, &text, &result);
  return result;
}

std::vector<napi_value> elements(napi_env env, napi_value array) {
  uint32_t length = 0;
  if (!array || napi_get_array_length(env, array, &length) != napi_ok) return {};
  std::vector<napi_value> result(length);
  for (uint32_t index = 0; index < length; ++index)
    napi_get_element(env, array, index, &result[index]);
  return result;
}

napi_value handle(napi_env env, uint64_t handle) {
  return text(env, std::to_string(handle));
}

napi_value rect(napi_env env, const peach_rect& box) {
  napi_value result;
  napi_create_object(env, &result);
  napi_set_named_property(env, result, "x", number(env, box.x));
  napi_set_named_property(env, result, "y", number(env, box.y));
  napi_set_named_property(env, result, "width", number(env, box.width));
  napi_set_named_property(env, result, "height", number(env, box.height));
  return result;
}

napi_value reject(napi_env env, const char* message) {
  napi_throw_error(env, nullptr, message);
  return nullptr;
}

struct ValueHost : peach::NapiValueHost {
  explicit ValueHost(napi_env env) : NapiValueHost(env) {}
  GtkWidget* widget = nullptr;
  bool outline(const peach_vector::VectorText& text, peach_vector::GlyphOutline& path) {
    shapeVectorText(widget, text, path);
    return true;
  }
};

struct Call {
  napi_env env;
  std::array<napi_value, 18> args{};
  size_t size = args.size();
  void* owner = nullptr;

  Call(napi_env env, napi_callback_info info) : env(env) {
    napi_get_cb_info(env, info, &size, args.data(), nullptr, &owner);
  }

  double num(size_t index) const {
    double result = 0;
    if (index < size) napi_get_value_double(env, args[index], &result);
    return result;
  }

  std::string string(size_t index) const {
    return index < size ? optionalText(env, args[index]).value_or("") : std::string{};
  }

  void skip() {
    if (size) {
      std::move(args.begin() + 1, args.begin() + size, args.begin());
      --size;
    }
  }

  // handles arrive as exact javascript numbers (web/handle.ts)
  uint64_t node(size_t index) const {
    double result = 0;
    if (index < size) napi_get_value_double(env, args[index], &result);
    return result > 0 ? static_cast<uint64_t>(result) : 0;
  }

  template<class T> std::span<T> array(size_t index, napi_typedarray_type expected) const {
    size_t length = 0;
    void* data = nullptr;
    napi_typedarray_type type;
    if (index >= size || napi_get_typedarray_info(env, args[index], &type, &length, &data, nullptr, nullptr)
        != napi_ok || type != expected)
      return {};
    return {static_cast<T*>(data), length};
  }

  void reference(size_t index, napi_ref& ref) const {
    if (ref) napi_delete_reference(env, ref);
    ref = nullptr;
    if (index >= size) return;
    napi_valuetype type;
    if (napi_typeof(env, args[index], &type) == napi_ok && type == napi_function)
      napi_create_reference(env, args[index], 1, &ref);
  }
};

struct WindowState {
  int width, height;
  bool focused, visible;
  double scale;
  std::string mode, display;
  bool operator==(const WindowState&) const = default;
};

WindowState readWindowState(GtkWindow* window);
napi_value windowState(napi_env env, const WindowState& state);
constexpr uint32_t animationRunning = 1, animationFinished = 3;

// drops the surface's open transaction, as the app's abandon would
void abandonTransaction(peach_core* core, peach_surface surface) {
  peach::core_calls::Value none;
  peach::core_calls::call(core, surface, uint32_t(PeachCoreOp::abandon), {}, none);
}

struct Host {
  struct Window {
    Window(Host& host, std::string identifier)
        : host(host), id(std::move(identifier)), desktop(host.application) {}
    ~Window() { close(); }

    void abandon() {
      if (desktop.core() && desktop.surface()) abandonTransaction(desktop.core(), desktop.surface());
    }

    void close() {
      abandon();
      desktop.close();
      if (onEvents) napi_delete_reference(host.env, std::exchange(onEvents, nullptr));
      domAnimations.clear();
      reportedState.reset();
      observeFrame = notifyFrame = false;
      pressedKeys.clear();
    }

    Host& host;
    const std::string id;
    Desktop desktop;
    napi_ref onEvents = nullptr;
    std::map<uint32_t, peach_node> domAnimations;
    std::optional<WindowState> reportedState;
    peach_device reportedDevice{};
    bool observeFrame = false, notifyFrame = false;

    bool hasPendingEvents() const {
      if (!onEvents || !desktop.mappedCanvas()) return false;
      auto* core = desktop.core();
      const auto surface = core->surfaces.find(desktop.surface());
      return notifyFrame || (surface != core->surfaces.end() && surface->second->pendingEvents);
    }
    std::unordered_set<guint> pressedKeys;
  };

  explicit Host(napi_env env) : env(env), primary(*this, "main") {}
  napi_env env;
  DesktopApplication application;
  Window primary;
  std::map<std::string, std::unique_ptr<Window>, std::less<>> windows;
  Window* current = nullptr;

  Window* find(std::string_view id) {
    if (id == primary.id) return &primary;
    const auto found = windows.find(id);
    return found == windows.end() ? nullptr : found->second.get();
  }

  Window& selected() {
    if (current) return *current;
    if (application.gtk()) {
      auto* active = gtk_application_get_active_window(application.gtk());
      for (auto& [id, window] : windows)
        if (window->desktop.window() == active) return *window;
    }
    return primary;
  }

  Window* windowOf(peach_surface surface) {
    auto* desktop = application.find(surface);
    if (desktop == &primary.desktop) return &primary;
    for (auto& [id, window] : windows)
      if (desktop == &window->desktop) return window.get();
    return nullptr;
  }

  Window* findNode(peach_node node) {
    auto* core = application.core();
    const int slot = core ? peach_core_impl::slotOf(core, node) : -1;
    return slot < 0 ? nullptr : windowOf(core->table->slot(slot).surface);
  }

  // the window whose surface the core is serving when it calls into the app
  Window& active() {
    auto* core = application.core();
    auto* window = core ? windowOf(core->active->surface) : nullptr;
    return window ? *window : selected();
  }

  struct Scope {
    Host& host;
    Window* previous;
    explicit Scope(Window& window)
        : host(window.host), previous(std::exchange(host.current, &window)) {}
    ~Scope() { host.current = previous; }
  };

  Desktop& desktop() { return selected().desktop; }
  bool running() const {
    return stay || primary.desktop.running() || std::ranges::any_of(windows,
        [](const auto& entry) { return entry.second->desktop.running(); });
  }
  bool configured = false, stay = false;

  std::unique_ptr<markdown::HostMarkdown> markdownHost;
  peach_vector::PathCommands paths;
  napi_ref onWindowChanged = nullptr, onResource = nullptr, onEvent = nullptr;
  struct VirtualView { uint32_t mode; int renderState; };
  std::map<peach_node, VirtualView> virtualViews;
  struct AudioPlayer {
    static constexpr std::array bandFrequencies{60., 170., 310., 600., 1000., 3000., 6000., 12000., 14000., 16000.};
    GstElement* stream = nullptr;
    GstAppSink* samples = nullptr;
    GstElement* sampleGate = nullptr;
    GstElement* preamp = nullptr;
    GstElement* panorama = nullptr;
    std::array<GObject*, bandFrequencies.size()> equalizerBands{};
    std::string error;
    bool hasSource = false;
    bool loop = false;
    bool finished = false;

    ~AudioPlayer() {
      if (stream) {
        gst_element_set_state(stream, GST_STATE_NULL);
        gst_object_unref(stream);
      }
      if (samples) gst_object_unref(samples);
      if (sampleGate) gst_object_unref(sampleGate);
      if (preamp) gst_object_unref(preamp);
      if (panorama) gst_object_unref(panorama);
      for (auto* band : equalizerBands) if (band) gst_object_unref(band);
    }

    bool seek(double seconds) {
      return gst_element_seek_simple(stream, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH,
          std::min(seconds * GST_SECOND, double(G_MAXINT64 - 1024)));
    }

    void update() {
      auto* bus = gst_element_get_bus(stream);
      constexpr auto messages = GstMessageType(GST_MESSAGE_ERROR | GST_MESSAGE_EOS);
      while (auto* message = gst_bus_pop_filtered(bus, messages)) {
        if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
          GError* failure = nullptr;
          gst_message_parse_error(message, &failure, nullptr);
          error = failure->message;
          g_error_free(failure);
        } else {
          finished = !loop || !seek(0);
        }
        gst_message_unref(message);
      }
      gst_object_unref(bus);
    }
  };
  std::map<std::string, AudioPlayer> audio;
  uint64_t nextAudio = 0;
  bool waiting = false;
  bool closeRequested = false;
  std::vector<std::pair<std::string, napi_deferred>> closingWindows;

  void destroyWindow(std::string_view id) {
    if (id == primary.id) primary.close();
    else if (auto found = windows.find(id); found != windows.end()) windows.erase(found);
  }

  void visitWindows(const auto& visit) {
    visit(primary);
    for (const auto& [id, window] : windows) visit(*window);
  }

  void finishClosing() {
    for (auto& [id, result] : std::exchange(closingWindows, {})) {
      destroyWindow(id);
      napi_resolve_deferred(env, result, boolean(env, true));
      wakeRuntime();
    }
    if (std::exchange(closeRequested, false)) closeDesktop();
  }

  void closeDesktop() {
    stay = false;
    primary.abandon();
    for (auto& [id, window] : windows) window->abandon();
    markdownHost.reset();
    windows.clear();
    primary.close();
    if (auto* core = application.core()) peach::core_calls::detach(core);
    application.close();
  }

  ~Host() {
    audio.clear();
    closeDesktop();
    for (auto ref : {onWindowChanged, onResource, onEvent})
      if (ref) napi_delete_reference(env, ref);
  }

  napi_value emit(napi_ref ref, std::initializer_list<napi_value> args) const {
    if (!ref) return nullptr;
    napi_value callback, receiver, result;
    napi_get_reference_value(env, ref, &callback);
    napi_get_undefined(env, &receiver);
    const auto status = napi_call_function(env, receiver, callback, args.size(), args.begin(), &result);
    wakeRuntime();
    return status == napi_ok ? result : nullptr;
  }
};

napi_value geometry(napi_env env, peach_core* core, peach_node node) {
  peach_mount_node record{};
  if (peach_layers_node(core, peach_layers_id(node), &record) != PEACH_OK || record.node != node) {
    napi_value value;
    napi_get_null(env, &value);
    return value;
  }
  auto page = record.frame;
  auto parent = record.parent;
  while (parent) {
    peach_mount_node ancestor{};
    if (peach_layers_node(core, peach_layers_id(parent), &ancestor) != PEACH_OK) break;
    page.x += ancestor.frame.x - ancestor.scroll_x;
    page.y += ancestor.frame.y - ancestor.scroll_y;
    parent = ancestor.parent;
  }
  const auto value = rect(env, record.frame);
  napi_set_named_property(env, value, "pageX", number(env, page.x));
  napi_set_named_property(env, value, "pageY", number(env, page.y));
  return value;
}

void updateVirtualViews(Host& host) {
  for (auto view = host.virtualViews.begin(); view != host.virtualViews.end();) {
    auto& [node, state] = *view;
    peach_virtual_view_record record{};
    const auto status = peach_mount_virtual_view(host.desktop().core(), node, &record);
    if (status == PEACH_E_STALE_HANDLE) {
      view = host.virtualViews.erase(view);
      continue;
    }
    ++view;
    if (status != PEACH_OK || record.mode == state.mode) continue;
    const auto previous = state.mode;
    state.mode = record.mode;
    if (state.mode == 0 && previous == 1 && state.renderState == 1) continue;
    const auto env = host.env;
    napi_value payload;
    napi_create_object(env, &payload);
    napi_set_named_property(env, payload, "mode", number(env, record.mode));
    napi_set_named_property(env, payload, "targetRect", rect(env, record.target));
    napi_set_named_property(env, payload, "thresholdRect", rect(env, record.threshold));
    host.emit(host.onEvent, {handle(env, node), text(env, "virtualView"), payload});
  }
}

napi_value coreError(napi_env env, peach_core* core, peach_status status);

napi_value linuxAudio(Host& host, const Call& call) {
  const auto env = call.env;
  const auto action = call.string(1);
  if (action == "create") {
    gst_init(nullptr, nullptr);
    auto id = std::to_string(++host.nextAudio);
    auto& player = host.audio.try_emplace(id).first->second;
    player.stream = gst_element_factory_make("playbin", nullptr);
    GError* pipelineError = nullptr;
    auto* sink = gst_parse_bin_from_description(
        "audioconvert ! audio/x-raw,format=F32LE ! volume name=preamp "
        "! equalizer-10bands name=equalizer ! audioconvert ! audio/x-raw,channels=2 ! audiopanorama name=panorama "
        "! tee name=audio audio. ! queue ! audioconvert ! autoaudiosink "
        "audio. ! queue leaky=downstream max-size-buffers=2 ! valve name=gate drop=true "
        "! audioconvert ! audio/x-raw,format=F32LE,channels=2,layout=interleaved "
        "! appsink name=samples sync=true async=false max-buffers=1 drop=true wait-on-eos=false",
        TRUE, &pipelineError);
    if (!player.stream || !sink || pipelineError) {
      if (sink) gst_object_unref(sink);
      host.audio.erase(id);
      const auto rejected = reject(env, pipelineError ? pipelineError->message :
          "Audio requires GStreamer playback, equalizer and app sink plugins");
      if (pipelineError) g_error_free(pipelineError);
      return rejected;
    }
    player.samples = GST_APP_SINK(gst_bin_get_by_name(GST_BIN(sink), "samples"));
    player.sampleGate = gst_bin_get_by_name(GST_BIN(sink), "gate");
    player.preamp = gst_bin_get_by_name(GST_BIN(sink), "preamp");
    player.panorama = gst_bin_get_by_name(GST_BIN(sink), "panorama");
    auto* equalizer = gst_bin_get_by_name(GST_BIN(sink), "equalizer");
    for (guint i = 0; i < player.equalizerBands.size(); ++i) {
      auto* band = gst_child_proxy_get_child_by_index(GST_CHILD_PROXY(equalizer), i);
      player.equalizerBands[i] = band;
      const auto hz = Host::AudioPlayer::bandFrequencies[i];
      gst_util_set_object_arg(band, "type", "peak");
      g_object_set(band, "freq", hz, "bandwidth", hz / std::sqrt(2.), nullptr);
    }
    gst_object_unref(equalizer);
    constexpr guint audioOnly = 1 << 1;
    gst_object_ref_sink(sink);
    g_object_set(player.stream, "flags", audioOnly, "audio-sink", sink, nullptr);
    gst_object_unref(sink);
    return text(env, id);
  }
  const auto entry = host.audio.find(call.string(2));
  if (entry == host.audio.end()) return reject(env, "Audio player was removed");
  auto& player = entry->second;
  auto* stream = player.stream;
  if (action == "status") {
    player.update();
    GstState state = GST_STATE_NULL;
    gst_element_get_state(stream, &state, nullptr, 0);
    gint64 position = 0, duration = 0;
    gst_element_query_position(stream, GST_FORMAT_TIME, &position);
    gst_element_query_duration(stream, GST_FORMAT_TIME, &duration);
    double volume = 1;
    gboolean muted = FALSE;
    g_object_get(stream, "volume", &volume, "mute", &muted, nullptr);
    napi_value status;
    napi_create_object(env, &status);
    const auto set = [&](const char* name, napi_value value) {
      napi_set_named_property(env, status, name, value);
    };
    const bool loaded = state >= GST_STATE_PAUSED && player.error.empty();
    set("currentTime", number(env, std::max<gint64>(position, 0) / double(GST_SECOND)));
    set("duration", number(env, std::max<gint64>(duration, 0) / double(GST_SECOND)));
    set("volume", number(env, volume));
    set("playing", boolean(env, loaded && state == GST_STATE_PLAYING && !player.finished));
    set("paused", boolean(env, loaded && state == GST_STATE_PAUSED));
    set("isLoaded", boolean(env, loaded));
    set("isBuffering", boolean(env, player.hasSource && !loaded && player.error.empty()));
    set("didJustFinish", boolean(env, player.finished));
    set("loop", boolean(env, player.loop));
    set("muted", boolean(env, muted));
    set("playbackRate", number(env, 1));
    set("shouldCorrectPitch", boolean(env, false));
    if (!player.error.empty()) set("error", text(env, player.error));
    return status;
  }
  if (action == "samples") {
    auto* sample = gst_app_sink_try_pull_sample(player.samples, 0);
    if (!sample) return nullptr;
    auto* buffer = gst_sample_get_buffer(sample);
    GstMapInfo map{};
    napi_value result = nullptr;
    if (gst_buffer_map(buffer, &map, GST_MAP_READ)) {
      const auto* values = reinterpret_cast<const float*>(map.data);
      const size_t frames = std::min<size_t>(map.size / (2 * sizeof(float)), 1024);
      napi_value channels;
      napi_create_array_with_length(env, 2, &channels);
      for (size_t i = 0; i < 2; ++i) {
        napi_value channel, samples;
        napi_create_object(env, &channel);
        napi_create_array_with_length(env, frames, &samples);
        for (size_t j = 0; j < frames; ++j)
          napi_set_element(env, samples, j, number(env, values[j * 2 + i]));
        napi_set_named_property(env, channel, "frames", samples);
        napi_set_element(env, channels, i, channel);
      }
      napi_create_object(env, &result);
      napi_set_named_property(env, result, "channels", channels);
      napi_set_named_property(env, result, "timestamp", number(env, GST_BUFFER_PTS(buffer) / double(GST_SECOND)));
      gst_buffer_unmap(buffer, &map);
    }
    gst_sample_unref(sample);
    return result;
  }
  if (action == "source") {
    const auto uri = call.string(3);
    gst_element_set_state(stream, GST_STATE_NULL);
    player.hasSource = !uri.empty();
    player.error.clear();
    player.finished = false;
    if (player.hasSource) {
      g_object_set(stream, "uri", uri.c_str(), nullptr);
      gst_element_set_state(stream, GST_STATE_PAUSED);
    }
  } else if (action == "play") {
    if (player.hasSource) {
      if (player.finished && player.seek(0)) player.finished = false;
      gst_element_set_state(stream, GST_STATE_PLAYING);
    }
  } else if (action == "pause") {
    if (player.hasSource) gst_element_set_state(stream, GST_STATE_PAUSED);
  } else if (action == "seek") {
    if (!player.seek(call.num(3))) return reject(env, "Audio source is not seekable");
    player.finished = false;
  } else if (action == "equalizer") {
    const auto gains = call.array<double>(5, napi_float64_array);
    if (gains.size() != player.equalizerBands.size())
      return reject(env, "Audio expected ten equalizer band gains");
    const bool enabled = call.num(3) != 0;
    g_object_set(player.preamp, "volume", enabled ? std::pow(10., call.num(4) / 20.) : 1., nullptr);
    for (size_t i = 0; i < gains.size(); ++i)
      g_object_set(player.equalizerBands[i], "gain", enabled ? gains[i] : 0., nullptr);
  } else if (action == "pan") g_object_set(player.panorama, "panorama", static_cast<gfloat>(call.num(3)), nullptr);
  else if (action == "volume") g_object_set(stream, "volume", call.num(3), nullptr);
  else if (action == "loop") player.loop = call.num(3) != 0;
  else if (action == "mute") g_object_set(stream, "mute", call.num(3) != 0, nullptr);
  else if (action == "sampling") g_object_set(player.sampleGate, "drop", call.num(3) == 0, nullptr);
  else if (action == "remove") host.audio.erase(entry);
  else return reject(env, "Unknown Linux audio operation");
  return nullptr;
}

napi_value hostCall(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  const auto op = call.string(0);
  auto* window = op == "commandsChanged" || op == "commandRole"
      ? host.find(call.string(3)) : host.findNode(call.node(1));
  const Host::Scope scope(window ? *window : host.selected());
  if (op == "linuxAudio") {
    if (!host.desktop().running() && call.string(1) != "remove") return nullptr;
    return linuxAudio(host, call);
  }
  if (!host.desktop().running()) return nullptr;
  auto* core = host.desktop().core();
  if (const auto code = peach_op_code(op); peach::core_calls::answers(code)) {
    const auto surface = host.desktop().surface();
    const peach_core_impl::SurfaceScope active(core, surface);
    return peach::napi::callCore(env, core, surface, code,
        std::span<const napi_value>(call.args.data() + 1, call.size ? call.size - 1 : 0));
  }
  if (op == "markdown") {
    napi_valuetype callbackType;
    if (call.size != 11 || napi_typeof(env, call.args[10], &callbackType) != napi_ok ||
        callbackType != napi_function || peach::core_calls::transaction(core, host.desktop().surface()))
      return reject(env, "markdown requires a presentation callback outside a transaction");
    const auto surface = host.desktop().surface();
    peach_core_impl::SurfaceScope scope(core, surface);
    if (!scope || core->active->layoutBatch)
      return reject(env, "markdown requires an active surface outside a layout batch");
    const double edit = call.num(4), first = call.num(8), end = call.num(9);
    if (!markdown::validInteger(edit, 0, 2) || !markdown::validInteger(first, -1, UINT32_MAX) ||
        !markdown::validInteger(end, 0, UINT32_MAX))
      return reject(env, "invalid markdown edit or window");
    const auto source = optionalText(env, call.args[2]);
    const auto configuration = optionalText(env, call.args[3]);
    if (!source || !configuration) return reject(env, "markdown source and configuration must be strings");
    const auto mode = static_cast<markdown::Edit>(edit);
    markdown::NapiMarkdownBridge bridge(env);
    if (!host.markdownHost) host.markdownHost = std::make_unique<markdown::HostMarkdown>(core);
    if (first < 0) core->active->layoutBatch.emplace();
    markdown::HostUpdate update;
    const auto status = host.markdownHost->update(call.node(1), surface, *source,
        *configuration, mode,
        call.num(5) != 0, call.num(6) != 0, call.num(7) != 0, int64_t(first), uint32_t(end), update);
    napi_status presented = napi_ok;
    if (status == PEACH_OK && update.changed) {
      const auto response = markdown::updateValue(bridge, update);
      napi_value receiver;
      napi_get_undefined(env, &receiver);
      presented = napi_call_function(env, receiver, call.args[10], 1, &response, nullptr);
    }
    abandonTransaction(core, surface);
    if (first < 0) peach_core_impl::finishLayoutBatch(core);
    if (status != PEACH_OK) return coreError(env, core, status);
    if (presented != napi_ok) return nullptr;
    if (update.sceneChanged) host.desktop().requestFrame();
    return update.changed ? nullptr : number(env, update.sealedSource);
  }
  if (op == "markdownTask") {
    const double block = call.num(2);
    if (!markdown::validInteger(block, 0, UINT32_MAX))
      return reject(env, "invalid markdown task index");
    peach_markdown_task task{};
    const auto status = host.markdownHost
        ? host.markdownHost->toggleTask(call.node(1), uint32_t(block), task) : PEACH_E_STATE;
    if (status != PEACH_OK) return coreError(env, core, status);
    markdown::NapiMarkdownBridge bridge(env);
    return markdown::taskValue(bridge, task);
  }
  if (op == "markdownRelease") {
    if (!host.markdownHost) return nullptr;
    const auto status = host.markdownHost->release(call.node(1));
    if (status != PEACH_OK) return coreError(env, core, status);
    host.desktop().requestFrame();
    return nullptr;
  }
  if (op == "markdownPrefetch") {
    markdown::HostMarkdown::prefetch(call.string(1), call.num(2) != 0);
    return nullptr;
  }
  if (op == "linuxInputOrigin") {
    const auto origin = host.desktop().inputOrigin();
    if (!origin) return nullptr;
    napi_value point;
    napi_create_object(env, &point);
    napi_set_named_property(env, point, "x", number(env, origin->x));
    napi_set_named_property(env, point, "y", number(env, origin->y));
    return point;
  }
  if (op == "gestureSwitchSize") {
    auto* widget = gtk_switch_new();
    g_object_ref_sink(widget);
    int width, height;
    gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &width, nullptr, nullptr);
    gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, width, nullptr, &height, nullptr, nullptr);
    g_object_unref(widget);
    napi_value size;
    napi_create_object(env, &size);
    napi_set_named_property(env, size, "width", number(env, width));
    napi_set_named_property(env, size, "height", number(env, height));
    return size;
  }
  if (op == "commandRole")
    return boolean(env, host.desktop().commandRole(call.string(1), call.num(2) != 0));
  if (op == "commandsChanged") {
    const auto snapshot = call.args[1];
    std::vector<Desktop::Command> commands;
    for (const auto entry : elements(env, property(env, snapshot, "commands"))) {
      const auto id = optionalText(env, property(env, entry, "id"));
      const auto label = optionalText(env, property(env, entry, "label"));
      if (!id || !label) return reject(env, "invalid Linux command");
      const auto shortcut = property(env, entry, "shortcut");
      napi_valuetype shortcutType;
      if (!shortcut || napi_typeof(env, shortcut, &shortcutType) != napi_ok ||
          (shortcutType != napi_undefined && shortcutType != napi_object))
        return reject(env, "invalid Linux command shortcut");
      const auto key = shortcutType == napi_object
          ? optionalText(env, property(env, shortcut, "key")) : std::nullopt;
      int32_t modifiers = 0;
      if (key) napi_get_value_int32(env, property(env, shortcut, "modifiers"), &modifiers);
      bool enabled = false, checked = false;
      napi_get_value_bool(env, property(env, entry, "enabled"), &enabled);
      const auto state = napi_get_value_bool(env, property(env, entry, "checked"), &checked);
      commands.push_back({*id, *label, key.value_or(""), modifiers, enabled,
          state == napi_ok ? std::optional<bool>(checked) : std::nullopt});
    }
    std::vector<Desktop::CommandMenu> menus;
    for (const auto entry : elements(env, property(env, snapshot, "menu"))) {
      const auto label = optionalText(env, property(env, entry, "label"));
      if (!label) return reject(env, "invalid Linux command menu");
      auto& menu = menus.emplace_back(Desktop::CommandMenu{*label, {}});
      for (const auto item : elements(env, property(env, entry, "items"))) {
        const auto id = optionalText(env, item);
        if (!id) return reject(env, "invalid Linux command menu item");
        menu.items.push_back(*id);
      }
    }
    host.desktop().setCommands(commands, menus, call.num(2) != 0);
    return nullptr;
  }

  const auto node = call.node(1);
  if (!node) return nullptr;
  if (op == "skinRipple" && call.size == 4) {
    host.desktop().skinRipple(call.string(2).c_str(), call.num(3));
    return nullptr;
  }
  if (op == "layerShader") {
    napi_valuetype sourceType;
    if (call.size == 6 && napi_typeof(env, call.args[2], &sourceType) == napi_ok && sourceType == napi_null)
      return nullptr;
    bool backdrop = false;
    if ((call.size != 5 && call.size != 6) || napi_get_value_bool(env, call.args[3], &backdrop) != napi_ok || backdrop ||
        !host.desktop().configureShader(node, call.string(2).c_str(), call.num(4)))
      return reject(env, "Linux could not configure the shader");
    return nullptr;
  }
  if (op == "layerShaderUniforms") {
    host.desktop().shaderUniforms(node, call.array<uint8_t>(2, napi_uint8_array));
    return nullptr;
  }
  if (op == "gpuCanvasFrame" && call.size == 8) {
    uint32_t width, height, stride;
    bool bgra, opaque;
    if (napi_get_value_uint32(env, call.args[2], &width) == napi_ok &&
        napi_get_value_uint32(env, call.args[3], &height) == napi_ok &&
        napi_get_value_uint32(env, call.args[4], &stride) == napi_ok &&
        napi_get_value_bool(env, call.args[6], &bgra) == napi_ok &&
        napi_get_value_bool(env, call.args[7], &opaque) == napi_ok)
      host.desktop().canvasFrame(node, width, height, stride, call.array<uint8_t>(5, napi_uint8_array), bgra, opaque);
    return nullptr;
  }
  if (op == "resetGPUCanvas" && call.size == 2) {
    if (peach_gpu_layer_clear(core, node) == PEACH_OK) host.desktop().requestFrame();
    return nullptr;
  }
  if (op == "uiMeasure") return geometry(env, core, node);
  if (op == "animateScroll") {
    const auto status = peach_core_animate_scroll(core, node, call.num(2), call.num(3));
    if (status != PEACH_OK) return coreError(env, core, status);
    host.desktop().requestFrame();
  } else if (op == "scrollTo" || op == "scrollToEnd") {
    double x = call.num(2), y = call.num(3);
    if (op == "scrollToEnd") {
      double content[2];
      if (!peach_node_content_size(core, node, content)) return nullptr;
      x = content[0];
      y = content[1];
    }
    const auto status = peach_core_scroll_to(core, node, x, y, 0);
    if (status != PEACH_OK) return coreError(env, core, status);
    host.desktop().requestFrame();
  } else if (op == "container" && call.size == 4) {
    auto reader = peach_container::Reader::open(call.array<uint8_t>(3, napi_uint8_array));
    if (!reader) return reject(env, "invalid Linux container record");
    if (reader->kind() == peach_container::kIFrame) {
      const auto iframe = peach_container::readIFrame(*reader);
      if (!iframe) return reject(env, "invalid Linux iframe");
      host.desktop().configureIFrame(node, std::string(iframe->html), std::string(iframe->title));
      return nullptr;
    }
    const auto spec = peach_container::readDesktopPresentation(*reader);
    if (!spec) return reject(env, "invalid Linux presentation");
    const auto dimension = [](double value) {
      return value > 0 && value <= std::numeric_limits<int>::max() ? int(std::ceil(value)) : 0;
    };
    host.desktop().configurePresentation(node, {
        spec->content, spec->popover, spec->open, spec->revision, spec->acknowledged,
        dimension(spec->width), dimension(spec->height), spec->manual});
  } else if (op == "clearPresentation") {
    host.desktop().clearPresentation(node);
  } else if (op == "linuxIFrameRelease" || op == "webViewRelease") {
    host.desktop().controls.removeIFrame(node);
  } else if (op == "webView" && call.size == 3) {
    const auto spec = parseJSON(env, call.args[2]);
    const auto source = property(env, spec, "source");
    host.desktop().configureWebView(node, {
        optionalText(env, property(env, source, "uri")).value_or(""),
        optionalText(env, property(env, source, "html")).value_or(""),
        optionalText(env, property(env, source, "baseUrl")).value_or(""),
        optionalText(env, property(env, spec, "injectedJavaScript")).value_or("")});
  } else if (op == "webViewCommand" && call.size == 4) {
    napi_value script = nullptr;
    napi_get_element(env, parseJSON(env, call.args[3]), 0, &script);
    host.desktop().controls.webViewCommand(node, call.string(2),
        optionalText(env, script).value_or(""));
  } else if (op == "virtualView") {
    const int renderState = call.num(3);
    auto [entry, added] = host.virtualViews.try_emplace(node,
        Host::VirtualView{call.num(2) != 0 ? 2u : 0u, renderState});
    entry->second.renderState = renderState;
    if (added) host.desktop().requestFrame();
  } else if (op == "gestureRemoveSwitch") {
    host.desktop().controls.removeToggle(node);
  } else if ((op == "gestureSwitch" || op == "activityIndicator") && call.size == 3) {
    const auto field = [&](const char* key) {
      napi_value result = nullptr;
      napi_get_named_property(env, call.args[2], key, &result);
      return result;
    };
    const auto flag = [&](const char* key) {
      bool result = false;
      napi_get_value_bool(env, field(key), &result);
      return result;
    };
    if (op == "activityIndicator") {
      uint32_t color;
      std::optional<uint32_t> styleColor;
      if (napi_get_value_uint32(env, field("color"), &color) == napi_ok) styleColor = color;
      host.desktop().controls.spinner(node, flag("animating"), flag("hidesWhenStopped"),
          optionalText(env, field("size")) == "large", styleColor);
      const auto status = peach_leaf_invalidate(core, node);
      if (status != PEACH_OK) return coreError(env, core, status);
    } else {
      host.desktop().controls.toggle(node, flag("value"), flag("disabled"),
          optionalText(env, field("label")).value_or(""), optionalText(env, field("hint")).value_or(""));
    }
    host.desktop().requestFrame();
  } else if (op == "linuxMenu" && call.size == 5) {
    bool enabled = false;
    uint32_t length = 0;
    if (napi_get_value_bool(env, call.args[3], &enabled) != napi_ok ||
        napi_get_array_length(env, call.args[4], &length) != napi_ok)
      return reject(env, "invalid Linux menu items");
    std::vector<std::string> labels;
    labels.reserve(length);
    for (uint32_t i = 0; i < length; ++i) {
      napi_value value;
      napi_get_element(env, call.args[4], i, &value);
      const auto label = optionalText(env, value);
      if (!label) return reject(env, "invalid Linux menu label");
      labels.push_back(*label);
    }
    host.desktop().controls.menu(node, call.string(2), enabled, labels);
    host.desktop().requestFrame();
  } else if (op == "linuxDropTarget" && call.size == 3) {
    bool enabled = false;
    napi_get_value_bool(env, call.args[2], &enabled);
    host.desktop().controls.setDropEnabled(node, enabled);
  } else if (op == "linuxTerminalConfigure" && call.size == 5) {
    bool inputEnabled = false;
    napi_get_value_bool(env, call.args[2], &inputEnabled);
    host.desktop().controls.terminal(node, inputEnabled, call.string(3), call.string(4));
    host.desktop().requestFrame();
  } else if (op == "linuxTerminalFeed" && call.size == 3) {
    host.desktop().controls.terminalFeed(node, call.array<uint8_t>(2, napi_uint8_array));
  } else if (op == "textInput" && call.size == 3) {
    const auto field = [&](const char* key) { return property(env, call.args[2], key); };
    const auto string = [&](const char* key) { return optionalText(env, field(key)); };
    const auto flag = [&](const char* key, bool initial = false) {
      bool result = initial;
      if (auto property = field(key)) napi_get_value_bool(env, property, &result);
      return result;
    };
    const auto integer = [&](const char* key) {
      int32_t result = 0;
      if (auto property = field(key)) napi_get_value_int32(env, property, &result);
      return result;
    };
    Controls::TextStyle style;
    const auto styleProps = field("style");
    napi_valuetype styleType;
    if (styleProps && napi_typeof(env, styleProps, &styleType) == napi_ok && styleType == napi_object) {
      const auto attribute = [&](const char* key) { return property(env, styleProps, key); };
      style.family = optionalText(env, attribute("fontFamily")).value_or("");
      style.align = optionalText(env, attribute("textAlign")).value_or("");
      const auto weight = attribute("fontWeight");
      style.weight = optionalText(env, weight).value_or("");
      int32_t weightNumber;
      if (weight && napi_get_value_int32(env, weight, &weightNumber) == napi_ok)
        style.weight = std::to_string(weightNumber);
      double size;
      if (const auto value = attribute("fontSize"); napi_get_value_double(env, value, &size) == napi_ok)
        style.size = size;
      if (const auto color = attribute("color")) {
        GdkRGBA rgba{};
        if (const auto text = optionalText(env, color); text && gdk_rgba_parse(&rgba, text->c_str()))
          style.color = rgba;
        else if (uint32_t argb; napi_get_value_uint32(env, color, &argb) == napi_ok)
          style.color = GdkRGBA{float((argb >> 16) & 255) / 255, float((argb >> 8) & 255) / 255,
              float(argb & 255) / 255, float(argb >> 24) / 255};
      }
    }
    host.desktop().controls.configure(node, {
        .text = string("text"),
        .placeholder = string("placeholder").value_or(""),
        .label = string("accessibilityLabel").value_or(""),
        .submitBehavior = string("submitBehavior").value_or(""),
        .eventCount = integer("mostRecentEventCount"),
        .maxLength = integer("maxLength"),
        .rows = integer("rows"),
        .multiline = flag("multiline"),
        .editable = flag("editable", true),
        .secure = flag("secureTextEntry"),
        .autoFocus = flag("autoFocus"),
        .style = std::move(style),
    });
    host.desktop().requestFrame();
  } else if (op == "textInputCommand" && call.size == 4) {
    const auto arg = [&](uint32_t index) {
      napi_value result = nullptr;
      napi_get_element(env, call.args[3], index, &result);
      return result;
    };
    const auto integer = [&](uint32_t index) {
      int32_t result = -1;
      if (auto value = arg(index)) napi_get_value_int32(env, value, &result);
      return result;
    };
    host.desktop().controls.command(node, call.string(2), integer(0), optionalText(env, arg(1)),
        integer(2), integer(3));
  }
  return nullptr;
}

napi_value coreError(napi_env env, peach_core* core, peach_status status) {
  char message[200]{};
  char error[256]{};
  peach_core_last_error(core, message, sizeof message);
  std::snprintf(error, sizeof error, "core operation failed (%u): %s", status, message);
  return reject(env, error);
}

using peach::napi_worklet::typedArray;

napi_value apply(napi_env env, napi_callback_info info) {
  Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  auto* window = host.find(call.string(0));
  if (!window) return reject(env, "unknown Linux window");
  const Host::Scope selected(*window);
  call.skip();
  auto* core = host.desktop().core();
  const auto surface = host.desktop().surface();
  if (!surface) return reject(env, "the Linux core surface is not ready");

  const auto words = call.array<uint32_t>(0, napi_uint32_array);
  const auto bytes = call.array<uint8_t>(1, napi_uint8_array);
  if (!words.data() && words.empty()) return reject(env, "a commit requires command and payload buffers");
  std::vector<uint32_t> result;
  const uint8_t empty = 0;
  const auto status = applyBridgeCommit(core, surface, words.data(), words.size(),
      bytes.empty() ? &empty : bytes.data(), bytes.size(), result, false);
  if (status != PEACH_OK) return coreError(env, core, status);
  host.desktop().requestFrame();
  return typedArray<uint32_t>(env, napi_uint32_array, result);
}

napi_value launchUri(napi_env env, GtkWindow* parent, const char* uri, bool awaitResult) {
  struct Result {
    napi_env env;
    napi_deferred promise;
  };
  napi_value promise = nullptr;
  auto result = awaitResult ? std::make_unique<Result>() : nullptr;
  if (result) {
    result->env = env;
    napi_create_promise(env, &result->promise, &promise);
  }
  auto* launcher = gtk_uri_launcher_new(uri);
  gtk_uri_launcher_launch(launcher, parent, nullptr,
      [](GObject* object, GAsyncResult* response, void* user) {
        std::unique_ptr<Result> result(static_cast<Result*>(user));
        GError* error = nullptr;
        if (gtk_uri_launcher_launch_finish(GTK_URI_LAUNCHER(object), response, &error)) {
          if (result) {
            napi_value value;
            napi_get_undefined(result->env, &value);
            napi_resolve_deferred(result->env, result->promise, value);
            wakeRuntime();
          }
          return;
        }
        if (result) {
          napi_value failure;
          napi_create_error(result->env, nullptr, text(result->env, error->message), &failure);
          napi_reject_deferred(result->env, result->promise, failure);
          wakeRuntime();
        } else if (!g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
          g_warning("Open URI: %s", error->message);
        }
        g_error_free(error);
      }, result.release());
  g_object_unref(launcher);
  return promise;
}

// the frame wakes the app's event drain when a css animation the app started finishes
void watchAnimation(Host::Window& window, const Call& call, napi_value reply) {
  const auto env = call.env;
  const auto op = static_cast<PeachCoreOp>(call.num(0));
  double value = 0;
  if (op == PeachCoreOp::cssAnimate) {
    napi_get_value_double(env, reply, &value);
    if (value) window.domAnimations.emplace(uint32_t(value), call.node(1));
  } else if (op == PeachCoreOp::cssAnimation && call.num(3) != PEACH_ANIMATION_READ) {
    napi_value state;
    napi_get_element(env, reply, 0, &state);
    napi_get_value_double(env, state, &value);
    const auto animation = uint32_t(call.num(2));
    if (value == animationRunning) window.domAnimations.insert_or_assign(animation, call.node(1));
    else window.domAnimations.erase(animation);
    if (value == animationFinished) window.observeFrame = true;
  }
}

napi_value operate(napi_env env, napi_callback_info info) {
  Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  auto* window = host.find(call.string(0));
  if (!window) return reject(env, "unknown Linux window");
  const Host::Scope selected(*window);
  call.skip();
  auto& desktop = window->desktop;
  auto* core = desktop.core();
  const auto surface = desktop.surface();
  if (!surface) return reject(env, "the Linux core surface is not ready");
  const peach_core_impl::SurfaceScope scope(core, surface);
  const auto op = uint32_t(call.num(0));
  if (peach::core_calls::answers(op)) {
    const auto reply = peach::napi::callCore(env, core, surface, op,
        std::span<const napi_value>(call.args.data() + 1, call.size ? call.size - 1 : 0));
    if (reply) watchAnimation(*window, call, reply);
    return reply;
  }
  napi_value result;
  napi_get_undefined(env, &result);
  switch (static_cast<PeachCoreOp>(op)) {
    case PeachCoreOp::createSurface: {
      const auto status = peach_focus_set_native_handler(core, [](void* user, peach_node node, uint32_t focused) {
        static_cast<Host::Window*>(user)->desktop.controls.command(node, focused ? "focus" : "blur", 0, std::nullopt, 0, 0);
      }, window);
      return status == PEACH_OK ? number(env, surface) : coreError(env, core, status);
    }
    case PeachCoreOp::setDevice:
    case PeachCoreOp::destroySurface:
    case PeachCoreOp::destroy: return result;
    case PeachCoreOp::uiMeasure: return geometry(env, core, call.node(1));
    case PeachCoreOp::openDOMLink: {
      const auto url = call.string(1);
      launchUri(env, desktop.window(), url.c_str(), false);
      return result;
    }
    case PeachCoreOp::wheelResolve:
      desktop.resolveWheel(call.num(1), call.num(2) != 0);
      desktop.requestFrame();
      return result;
    default: return reject(env, "core operation is unavailable on Linux");
  }
}

void bindWindow(Host::Window& window) {
  auto& host = window.host;
  window.desktop.presentationEvent = [&host, &window](peach_node node, uint32_t revision, uint32_t count) {
    const auto env = host.env;
    napi_value payload;
    napi_create_object(env, &payload);
    napi_set_named_property(env, payload, "revision", number(env, revision));
    napi_set_named_property(env, payload, "eventCount", number(env, count));
    napi_set_named_property(env, payload, "isPresented", boolean(env, false));
    const Host::Scope active(window);
    const auto result = host.emit(host.onEvent, {handle(env, node), text(env, "containerPresentation"), payload});
    bool allowed = false;
    if (result) napi_get_value_bool(env, result, &allowed);
    return allowed;
  };
  window.desktop.controls.emit = [&host, &window](peach_node node, std::string_view name, const Controls::Event& event) {
    const auto env = host.env;
    // a field took or left the GTK focus itself
    auto* core = window.desktop.core();
    const auto surface = window.desktop.surface();
    const auto current = peach_focus_current(core, surface, nullptr);
    if ((name == "focus" && current != node) || (name == "blur" && current == node))
      peach_focus_set(core, surface, name == "focus" ? node : PEACH_NODE_NONE, PEACH_FOCUS_ORIGIN_NATIVE, nullptr);
    napi_value payload, selection;
    napi_create_object(env, &payload);
    napi_create_object(env, &selection);
    napi_set_named_property(env, selection, "start", number(env, event.start));
    napi_set_named_property(env, selection, "end", number(env, event.end));
    napi_set_named_property(env, payload, "selection", selection);
    napi_set_named_property(env, payload, "eventCount", number(env, event.eventCount));
    napi_set_named_property(env, payload, "text", text(env, event.text));
    if (!event.key.empty()) {
      napi_set_named_property(env, payload, "key", text(env, event.key));
      napi_set_named_property(env, payload, "shiftKey", boolean(env, event.modifiers & GDK_SHIFT_MASK));
      napi_set_named_property(env, payload, "ctrlKey", boolean(env, event.modifiers & GDK_CONTROL_MASK));
      napi_set_named_property(env, payload, "altKey", boolean(env, event.modifiers & GDK_ALT_MASK));
      napi_set_named_property(env, payload, "metaKey", boolean(env, event.modifiers & GDK_SUPER_MASK));
    }
    host.emit(host.onEvent, {handle(env, node), text(env, name), payload, text(env, window.id)});
  };
  window.desktop.controls.toggleChanged = [&host](peach_node node, bool value) {
    const auto env = host.env;
    host.emit(host.onEvent, {handle(env, node), text(env, "switchChange"), boolean(env, value)});
  };
  window.desktop.controls.menuSelected = [&host](peach_node node, int index) {
    const auto env = host.env;
    host.emit(host.onEvent, {handle(env, node), text(env, "linuxMenuSelected"), number(env, index)});
  };
  window.desktop.command = [&host, &window](std::string_view id) {
    const auto env = host.env;
    host.emit(host.onEvent, {text(env, window.id), text(env, "linuxCommand"), text(env, id)});
  };
  window.desktop.controls.filesDropped = [&host](peach_node node, const std::vector<std::string>& paths) {
    const auto env = host.env;
    napi_value files;
    napi_create_array_with_length(env, paths.size(), &files);
    for (size_t index = 0; index < paths.size(); ++index)
      napi_set_element(env, files, index, text(env, paths[index]));
    host.emit(host.onEvent, {handle(env, node), text(env, "linuxFilesDropped"), files});
  };
  window.desktop.controls.terminalInput = [&host](peach_node node, std::string_view base64) {
    const auto env = host.env;
    host.emit(host.onEvent, {handle(env, node), text(env, "terminalInput"), text(env, base64)});
  };
  window.desktop.controls.terminalViewport = [&host](peach_node node, int cols, int rows) {
    const auto env = host.env;
    napi_value viewport;
    napi_create_object(env, &viewport);
    napi_set_named_property(env, viewport, "cols", number(env, cols));
    napi_set_named_property(env, viewport, "rows", number(env, rows));
    host.emit(host.onEvent, {handle(env, node), text(env, "terminalViewport"), viewport});
  };
  window.desktop.controls.iframeLoaded = [&host](peach_node node) {
    const auto env = host.env;
    host.emit(host.onEvent, {handle(env, node), text(env, "iframeLoad")});
  };
  window.desktop.controls.webViewEvent = [&host](peach_node node, const char* event, std::string payload) {
    const auto env = host.env;
    napi_value detail;
    napi_create_array_with_length(env, 2, &detail);
    napi_set_element(env, detail, 0, text(env, event));
    napi_set_element(env, detail, 1, text(env, payload));
    host.emit(host.onEvent, {handle(env, node), text(env, "webView"), detail});
  };
  window.desktop.windowChanged = [&host, &window](const peach_device& device) {
    const auto state = readWindowState(window.desktop.window());
    if (!state.focused) window.pressedKeys.clear();
    const auto& previous = window.reportedDevice;
    if (window.reportedState == state && previous.width == device.width &&
        previous.height == device.height && previous.scale == device.scale &&
        previous.dark == device.dark) return;
    window.reportedState = state;
    window.reportedDevice = device;
    const auto env = host.env;
    const Host::Scope selected(window);
    host.emit(host.onWindowChanged, {text(env, window.id), windowState(env, state),
        number(env, device.width), number(env, device.height), number(env, device.scale),
        boolean(env, device.dark)});
  };
  window.desktop.frame = [&host, &window](double time) {
    const Host::Scope selected(window);
    const auto env = host.env;
    if (!window.onEvents) return;
    if (const auto status = window.desktop.paint(time); status != PEACH_OK) {
      coreError(env, window.desktop.core(), status);
      return;
    }
    updateVirtualViews(host);
    auto* core = window.desktop.core();
    window.notifyFrame |= std::exchange(window.observeFrame, false);
    std::erase_if(window.domAnimations, [&](const auto& animation) {
      double values[2]{};
      const auto state = peach_css_animation(core, animation.second, animation.first, PEACH_ANIMATION_READ, 0, values);
      window.notifyFrame |= state == animationFinished;
      return state != animationRunning;
    });
    if (peach_value_take_changed(core, 1)) {
      napi_value global, sample;
      napi_valuetype type;
      if (napi_get_global(env, &global) == napi_ok &&
          napi_get_named_property(env, global, "peachSampleValues", &sample) == napi_ok &&
          napi_typeof(env, sample, &type) == napi_ok && type == napi_function) {
        napi_call_function(env, global, sample, 0, nullptr, nullptr);
        wakeRuntime();
      }
    }
  };
  window.desktop.key = [&host, &window](bool down, guint value, guint code, GdkModifierType modifiers) {
    const Host::Scope selected(window);
    const bool repeat = down && !window.pressedKeys.insert(code).second;
    if (!down) window.pressedKeys.erase(code);
    const char* name = gdk_keyval_name(value);
    char utf8[7]{};
    const auto character = gdk_keyval_to_unicode(value);
    if (character && !g_unichar_iscntrl(character)) {
      g_unichar_to_utf8(character, utf8);
      name = utf8;
    }
    switch (value) {
      case GDK_KEY_Return: case GDK_KEY_KP_Enter: name = "Enter"; break;
      case GDK_KEY_ISO_Left_Tab: case GDK_KEY_KP_Tab: name = "Tab"; break;
      case GDK_KEY_Left: case GDK_KEY_KP_Left: name = "ArrowLeft"; break;
      case GDK_KEY_Right: case GDK_KEY_KP_Right: name = "ArrowRight"; break;
      case GDK_KEY_Up: case GDK_KEY_KP_Up: name = "ArrowUp"; break;
      case GDK_KEY_Down: case GDK_KEY_KP_Down: name = "ArrowDown"; break;
      case GDK_KEY_Shift_L: case GDK_KEY_Shift_R: name = "Shift"; break;
      case GDK_KEY_Control_L: case GDK_KEY_Control_R: name = "Control"; break;
      case GDK_KEY_Alt_L: case GDK_KEY_Alt_R: name = "Alt"; break;
      case GDK_KEY_Super_L: case GDK_KEY_Super_R: case GDK_KEY_Meta_L: case GDK_KEY_Meta_R: name = "Meta"; break;
      case GDK_KEY_Caps_Lock: name = "CapsLock"; break;
      case GDK_KEY_Num_Lock: name = "NumLock"; break;
      case GDK_KEY_ISO_Level3_Shift: name = "AltGraph"; break;
      case GDK_KEY_Menu: name = "ContextMenu"; break;
      case GDK_KEY_Page_Up: case GDK_KEY_KP_Page_Up: name = "PageUp"; break;
      case GDK_KEY_Page_Down: case GDK_KEY_KP_Page_Down: name = "PageDown"; break;
      case GDK_KEY_KP_Home: name = "Home"; break;
      case GDK_KEY_KP_End: name = "End"; break;
      case GDK_KEY_KP_Insert: name = "Insert"; break;
      case GDK_KEY_KP_Delete: name = "Delete"; break;
    }
    if (!name || value == GDK_KEY_VoidSymbol) name = "Unidentified";
    else if (std::string_view(name).starts_with("dead_")) name = "Dead";
    const auto modifier = [&](GdkModifierType mask, guint left, guint right) {
      return code == left + xkbOffset || code == right + xkbOffset
          ? window.pressedKeys.contains(left + xkbOffset) || window.pressedKeys.contains(right + xkbOffset)
          : (modifiers & mask) != 0;
    };
    const auto physical = physicalCode(code);
    peach_key_event key{};
    key.phase = down ? PEACH_KEY_DOWN : PEACH_KEY_UP;
    key.modifiers = (modifier(GDK_SHIFT_MASK, KEY_LEFTSHIFT, KEY_RIGHTSHIFT) ? PEACH_KEY_SHIFT : 0) |
        (modifier(GDK_CONTROL_MASK, KEY_LEFTCTRL, KEY_RIGHTCTRL) ? PEACH_KEY_CONTROL : 0) |
        (modifier(GDK_ALT_MASK, KEY_LEFTALT, KEY_RIGHTALT) && value != GDK_KEY_ISO_Level3_Shift ? PEACH_KEY_ALT : 0) |
        (modifier(GDK_SUPER_MASK, KEY_LEFTMETA, KEY_RIGHTMETA) ? PEACH_KEY_META : 0) |
        (modifiers & GDK_LOCK_MASK ? PEACH_KEY_CAPS_LOCK : 0);
    key.repeat = repeat;
    auto* core = window.desktop.core();
    const auto surface = window.desktop.surface();
    key.composing = window.desktop.controls.composing(peach_focus_current(core, surface, nullptr));
    key.key = name;
    key.key_len = std::strlen(name);
    key.code = physical.data();
    key.code_len = physical.size();
    key.time_ms = g_get_monotonic_time() / 1000.0;
    uint32_t handled = 0;
    if (peach_input_key(core, surface, &key, &handled) != PEACH_OK) return false;
    window.desktop.requestFrame();
    return handled != 0;
  };
  window.desktop.closeRequest = [&host, &window] {
    if (!host.configured) return false;
    const auto env = host.env;
    host.emit(host.onEvent, {text(env, window.id), text(env, "linuxWindowCloseRequested")});
    return true;
  };
}

napi_value start(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  call.reference(2, host.onWindowChanged);
  call.reference(3, host.onResource);
  call.reference(4, host.onEvent);
  host.application.resource = [&host](peach_resource id, std::string_view url) {
    host.emit(host.onResource, {number(host.env, id), text(host.env, url)});
  };
  bindWindow(host.primary);
  host.application.activate = [&host] {
    if (host.configured) {
      host.emit(host.onEvent, {text(host.env, "main"), text(host.env, "linuxWindowReopen")});
    } else if (host.primary.desktop.running()) {
      host.primary.desktop.present();
    }
  };
  const auto title = call.string(1);
  if (!host.application.open(call.string(0).c_str(), title.c_str()))
    return reject(env, "could not open the Linux desktop application");
  if (host.application.remote()) return boolean(env, false);
  if (!host.primary.desktop.open(title.c_str(), {}))
    return reject(env, "could not open the Linux desktop host");
  const peach_gesture_host gestures{&host, nullptr,
    [](void* user, peach_recognizer recognizer, peach_pointer_phase phase,
       const peach_gesture_pointer* points, size_t count, double, uint32_t contentTouch) {
      auto& host = *static_cast<Host*>(user);
      const auto env = host.env;
      napi_value batch;
      napi_create_array_with_length(env, count, &batch);
      for (size_t index = 0; index < count; ++index) {
        const auto& point = points[index];
        napi_value entry;
        napi_create_object(env, &entry);
        napi_set_named_property(env, entry, "pointer", number(env, point.pointer));
        napi_set_named_property(env, entry, "stationary", boolean(env, point.stationary));
        napi_set_named_property(env, entry, "x", number(env, point.x));
        napi_set_named_property(env, entry, "y", number(env, point.y));
        napi_set_named_property(env, entry, "surfaceX", number(env, point.surface_x));
        napi_set_named_property(env, entry, "surfaceY", number(env, point.surface_y));
        napi_set_element(env, batch, index, entry);
      }
      napi_value payload;
      napi_create_object(env, &payload);
      napi_set_named_property(env, payload, "phase", number(env, phase));
      napi_set_named_property(env, payload, "points", batch);
      napi_set_named_property(env, payload, "contentTouch", boolean(env, contentTouch));
      host.emit(host.onEvent, {handle(env, recognizer), text(env, "gesturePointer"), payload});
    }};
  peach_core_set_gesture_host(host.application.core(), &gestures);
  peach::core_calls::attach(host.application.core(), {
    &host,
    // a throw stays pending for the caller, or for the main loop to report
    [](void* user, const peach::core_calls::Value& function, std::span<const peach::core_calls::Value> args,
        peach::core_calls::Value& result) {
      auto& host = *static_cast<Host*>(user);
      const Host::Scope scope(host.active());
      return peach::napi::invokeHeld(host.env, function, args, result);
    },
    [](void* user, std::string_view selection) {
      if (auto* window = static_cast<Host*>(user)->active().desktop.window()) {
        const std::string value(selection);
        gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(window)), value.c_str());
      }
    },
    nullptr,
    nullptr,
    [](void* user, bool committed) {
      if (committed) static_cast<Host*>(user)->active().desktop.requestFrame();
    },
  });
  return boolean(env, host.running());
}

WindowState readWindowState(GtkWindow* window) {
  int width, height;
  gtk_window_get_default_size(window, &width, &height);
  auto* widget = GTK_WIDGET(window);
  if (gtk_widget_get_width(widget) > 0) width = gtk_widget_get_width(widget);
  if (gtk_widget_get_height(widget) > 0) height = gtk_widget_get_height(widget);
  auto* surface = gtk_native_get_surface(GTK_NATIVE(window));
  const auto state = surface && GDK_IS_TOPLEVEL(surface)
      ? gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) : GdkToplevelState(0);
  auto* monitor = surface ? gdk_display_get_monitor_at_surface(
      gdk_surface_get_display(surface), surface) : nullptr;
  const auto* connector = monitor ? gdk_monitor_get_connector(monitor) : nullptr;
  const auto mode = state & GDK_TOPLEVEL_STATE_MINIMIZED ? "minimized" :
      state & GDK_TOPLEVEL_STATE_FULLSCREEN ? "fullscreen" :
      state & GDK_TOPLEVEL_STATE_MAXIMIZED ? "maximized" : "normal";
  return {width, height, bool(gtk_window_is_active(window)), bool(gtk_widget_get_visible(widget)),
      surface ? gdk_surface_get_scale(surface) : 1, mode, connector ? connector : ""};
}

napi_value windowState(napi_env env, const WindowState& state) {
  napi_value result, size;
  napi_create_object(env, &result);
  napi_create_array_with_length(env, 2, &size);
  napi_set_element(env, size, 0, number(env, state.width));
  napi_set_element(env, size, 1, number(env, state.height));
  napi_set_named_property(env, result, "size", size);
  napi_set_named_property(env, result, "focused", boolean(env, state.focused));
  napi_set_named_property(env, result, "visible", boolean(env, state.visible));
  napi_set_named_property(env, result, "mode", text(env, state.mode));
  napi_set_named_property(env, result, "scale", number(env, state.scale));
  napi_set_named_property(env, result, "display", text(env, state.display));
  return result;
}

void setWindowMode(GtkWindow* window, std::string_view mode) {
  if (mode == "normal") {
    gtk_window_unminimize(window);
    gtk_window_unmaximize(window);
    gtk_window_unfullscreen(window);
  } else if (mode == "minimized") gtk_window_minimize(window);
  else if (mode == "maximized") {
    gtk_window_unfullscreen(window);
    gtk_window_maximize(window);
  } else if (mode == "fullscreen") gtk_window_fullscreen(window);
}

napi_value desktopWindow(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  const auto op = call.string(0);
  if (op == "configure") {
    host.configured = true;
    host.stay = call.num(1) != 0;
    return nullptr;
  }
  const auto id = call.string(1);
  auto* binding = host.find(id);
  const auto length = [&](size_t index, double minimum) {
    const auto raw = call.num(index);
    return std::isfinite(raw) ? int(std::clamp(raw, minimum, double(INT_MAX))) : int(minimum);
  };
  if (op == "open") {
    const auto title = call.string(2);
    auto* owner = host.find(call.string(9));
    const Desktop::WindowStyle style{length(3, 1), length(4, 1), length(5, 0), length(6, 0),
        call.num(7) != 0, call.num(8) != 0, owner ? owner->desktop.window() : nullptr, call.num(10) != 0,
        call.num(8) == 2, call.num(8) == 3};
    if (!binding) {
      auto created = std::make_unique<Host::Window>(host, id);
      bindWindow(*created);
      if (!created->desktop.open(title.c_str(), style)) return nullptr;
      binding = host.windows.emplace(id, std::move(created)).first->second.get();
    } else if (binding->desktop.window()) {
      binding->reportedState.reset();
      binding->desktop.setTitle(title.c_str());
      binding->desktop.configure(style);
    } else if (!binding->desktop.open(title.c_str(), style)) {
      return nullptr;
    }
    auto* window = binding->desktop.window();
    const auto mode = call.string(11);
    if (!mode.empty() && mode != "normal") setWindowMode(window, mode);
    return windowState(env, readWindowState(window));
  }
  auto* window = binding ? binding->desktop.window() : nullptr;
  if (!window) return nullptr;
  if (op == "focus") {
    binding->desktop.present();
    return boolean(env, gtk_window_is_active(window));
  }
  if (op == "title") binding->desktop.setTitle(call.string(2).c_str());
  else if (op == "subtitle") binding->desktop.setSubtitle(call.string(2).c_str());
  else if (op == "close") gtk_window_close(window);
  else if (op == "destroy") {
    napi_deferred done;
    napi_value promise;
    napi_create_promise(env, &done, &promise);
    host.closingWindows.emplace_back(id, done);
    if (host.waiting) g_main_context_wakeup(g_main_context_default());
    else host.finishClosing();
    return promise;
  } else if (op == "size") {
    gtk_window_set_default_size(window, length(2, 1), length(3, 1));
  } else if (op == "mode") {
    setWindowMode(window, call.string(2));
  } else if (op == "level") {
    const auto* parent = host.find(call.string(2));
    gtk_window_set_transient_for(window, parent && parent != binding ? parent->desktop.window() : nullptr);
  } else if (op == "appearance") {
    const auto appearance = call.string(2);
    binding->desktop.setAppearance(appearance == "system" ? std::nullopt : std::optional(appearance == "dark"));
  }
  binding->desktop.requestFrame();
  return windowState(env, readWindowState(window));
}

Host* embeddedHost = nullptr;
bool embeddedFrameArmed = false;

napi_value attachRoot(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  if (auto* window = host.find(call.string(0))) {
    call.reference(1, window->onEvents);
    window->desktop.requestFrame();
  }
  return nullptr;
}

napi_value headlessSnapshot(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& desktop = static_cast<Host*>(call.owner)->primary.desktop;
  napi_value result;
  napi_create_array(env, &result);
  if (!desktop.mappedCanvas() || !desktop.surface()) return result;

  std::vector<peach_node> nodes;
  peach_mount_read(desktop.core(), desktop.surface(), [](void* user, const peach_mount_node* mount) {
    if (mount->opacity > 0) static_cast<std::vector<peach_node>*>(user)->push_back(mount->node);
  }, &nodes);
  const auto view = [](peach_accessibility_string value) {
    return value.len ? std::string_view(value.utf8, value.len) : std::string_view{};
  };
  static constexpr std::string_view roles[] = {"text", "button", "link", "img", "text",
      "heading", "searchbox", "slider", "switch", "button", "tab", "text", "checkbox",
      "radio", "button", "tablist", "progressbar"};
  uint32_t index = 0;
  for (const auto node : nodes) {
    peach_accessibility_record record{};
    peach_accessibility_read(desktop.core(), node, &record);
    if (record.flags & (PEACH_ACCESSIBILITY_HIDDEN | PEACH_ACCESSIBILITY_EXCLUDED)) continue;
    const auto read = [&](auto property) {
      std::string value(property(desktop.core(), node, nullptr, 0), '\0');
      if (!value.empty()) property(desktop.core(), node, value.data(), value.size());
      return value;
    };
    const auto name = read(peach_accessibility_label);
    auto role = view(record.semantic_role);
    if (role.empty()) role = record.role < std::size(roles) ? roles[record.role] : "text";
    const auto id = view(record.identifier);
    if (name.empty() && id.empty() && role == "text") continue;
    peach_rect bounds{};
    if (peach_node_bounding_client_rect(desktop.core(), node, &bounds) != PEACH_OK ||
        bounds.width <= 0 || bounds.height <= 0) continue;
    const auto content = read(peach_accessibility_text);
    auto value = view(record.value);
    if (value.empty()) value = content.empty() ? std::string_view(name) : std::string_view(content);
    auto item = rect(env, bounds);
    if (!id.empty()) napi_set_named_property(env, item, "id", text(env, id));
    napi_set_named_property(env, item, "role", text(env, role));
    napi_set_named_property(env, item, "name", text(env, name));
    napi_set_named_property(env, item, "text", text(env, value));
    napi_set_element(env, result, index++, item);
  }
  return result;
}

napi_value headlessFrame(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& desktop = static_cast<Host*>(call.owner)->primary.desktop;
  auto* canvas = desktop.mappedCanvas();
  if (!canvas || !desktop.hasPresented()) return boolean(env, false);
  if (call.size == 3) {
    const auto node = peach_mount_hit_test(desktop.core(), desktop.surface(), call.num(0), call.num(1));
    if (!desktop.controls.fill(node, call.string(2))) return boolean(env, false);
  } else if (call.size && !desktop.tap(call.num(0), call.num(1))) {
    return boolean(env, false);
  }

  struct Completion {
    napi_env env;
    napi_deferred deferred;
    gulong signal;
  };
  auto* complete = new Completion{env, nullptr, 0};
  napi_value promise;
  napi_create_promise(env, &complete->deferred, &promise);
  auto* clock = gtk_widget_get_frame_clock(canvas);
  complete->signal = g_signal_connect_data(clock, "after-paint",
      G_CALLBACK(+[](GdkFrameClock* clock, Completion* complete) {
        napi_resolve_deferred(complete->env, complete->deferred, boolean(complete->env, true));
        wakeRuntime();
        g_signal_handler_disconnect(clock, complete->signal);
      }), complete, +[](gpointer data, GClosure*) { delete static_cast<Completion*>(data); },
      G_CONNECT_AFTER);
  gdk_frame_clock_request_phase(clock, GDK_FRAME_CLOCK_PHASE_AFTER_PAINT);
  return promise;
}

napi_value requestFrame(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  if (auto* window = call.size ? host.find(call.string(0)) : &host.selected()) {
    window->observeFrame = true;
    window->desktop.requestFrame();
  }
  return nullptr;
}

napi_value resourceReady(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  const auto id = static_cast<peach_resource>(call.num(0));
  static_cast<Host*>(call.owner)->application.resourceReady(id, call.array<uint8_t>(1, napi_uint8_array));
  return nullptr;
}

napi_value openLink(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& desktop = static_cast<Host*>(call.owner)->desktop();
  const auto url = call.string(0);
  return launchUri(env, desktop.window(), url.c_str(), true);
}

struct DesktopPromise {
  explicit DesktopPromise(napi_env env) : env(env) {
    napi_create_promise(env, &deferred, &value);
  }
  napi_env env;
  napi_deferred deferred;
  napi_value value;

  void fail(const char* message) const {
    napi_value error;
    napi_create_error(env, nullptr, text(env, message), &error);
    napi_reject_deferred(env, deferred, error);
    wakeRuntime();
  }
  void resolve(napi_value result) const {
    napi_resolve_deferred(env, deferred, result);
    wakeRuntime();
  }
};

napi_value notificationRequest(const Call& call, const char* method, GVariant* args) {
  auto& desktop = static_cast<Host*>(call.owner)->desktop();
  auto* app = G_APPLICATION(gtk_window_get_application(desktop.window()));
  auto* bus = g_application_get_dbus_connection(app);
  auto pending = std::make_unique<DesktopPromise>(call.env);
  const auto promise = pending->value;
  if (!bus) {
    g_variant_unref(g_variant_ref_sink(args));
    pending->fail("The notification portal needs a desktop session bus");
    return promise;
  }
  g_dbus_connection_call(bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
      "org.freedesktop.portal.Notification", method, args, G_VARIANT_TYPE_UNIT,
      G_DBUS_CALL_FLAGS_NONE, -1, nullptr, [](GObject* object, GAsyncResult* response, void* user) {
    std::unique_ptr<DesktopPromise> pending(static_cast<DesktopPromise*>(user));
    GError* error = nullptr;
    auto* result = g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), response, &error);
    if (error) {
      pending->fail(error->message);
      g_error_free(error);
    } else {
      napi_value value;
      napi_get_undefined(pending->env, &value);
      pending->resolve(value);
      g_variant_unref(result);
    }
  }, pending.release());
  g_main_context_wakeup(g_main_context_default());
  return promise;
}

napi_value sendNotification(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  const auto title = call.string(1), body = call.string(2);
  GVariantBuilder content;
  g_variant_builder_init(&content, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&content, "{sv}", "title",
      g_variant_new_string(title.empty() ? g_get_application_name() : title.c_str()));
  if (!body.empty())
    g_variant_builder_add(&content, "{sv}", "body", g_variant_new_string(body.c_str()));
  return notificationRequest(call, "AddNotification",
      g_variant_new("(sa{sv})", call.string(0).c_str(), &content));
}

napi_value withdrawNotification(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  return notificationRequest(call, "RemoveNotification", g_variant_new("(s)", call.string(0).c_str()));
}

napi_value readClipboard(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  const auto& desktop = static_cast<Host*>(call.owner)->desktop();
  auto* clipboard = gtk_widget_get_clipboard(GTK_WIDGET(desktop.window()));
  auto pending = std::make_unique<DesktopPromise>(env);
  const auto promise = pending->value;
  gdk_clipboard_read_text_async(clipboard, nullptr, [](GObject* object, GAsyncResult* response, void* user) {
    std::unique_ptr<DesktopPromise> pending(static_cast<DesktopPromise*>(user));
    GError* error = nullptr;
    auto* value = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(object), response, &error);
    if (error && !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED)) pending->fail(error->message);
    else pending->resolve(text(pending->env, value ? value : ""));
    g_clear_error(&error);
    g_free(value);
  }, pending.release());
  g_main_context_wakeup(g_main_context_default());
  return promise;
}

napi_value writeClipboard(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  const auto& desktop = static_cast<Host*>(call.owner)->desktop();
  auto* clipboard = gtk_widget_get_clipboard(GTK_WIDGET(desktop.window()));
  const auto value = call.string(0);
  gdk_clipboard_set_text(clipboard, value.c_str());
  return boolean(env, true);
}

napi_value promptAttachmentPath(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& desktop = static_cast<Host*>(call.owner)->desktop();
  auto* dialog = ADW_MESSAGE_DIALOG(adw_message_dialog_new(desktop.window(), "Attach path", nullptr));
  auto* entry = GTK_ENTRY(gtk_entry_new());
  gtk_entry_set_placeholder_text(entry, "/path/to/file");
  gtk_accessible_update_property(GTK_ACCESSIBLE(entry), GTK_ACCESSIBLE_PROPERTY_LABEL, "File path", -1);
  adw_message_dialog_set_extra_child(dialog, GTK_WIDGET(entry));
  adw_message_dialog_add_responses(dialog, "cancel", "Cancel", "add", "Add", nullptr);
  adw_message_dialog_set_response_appearance(dialog, "add", ADW_RESPONSE_SUGGESTED);
  adw_message_dialog_set_default_response(dialog, "add");
  adw_message_dialog_set_close_response(dialog, "cancel");
  adw_message_dialog_set_response_enabled(dialog, "add", FALSE);
  gtk_entry_set_activates_default(entry, TRUE);
  g_signal_connect(entry, "changed", G_CALLBACK(+[](GtkEditable* entry, AdwMessageDialog* dialog) {
    adw_message_dialog_set_response_enabled(dialog, "add", *gtk_editable_get_text(entry) != '\0');
  }), dialog);

  struct PathPrompt : DesktopPromise {
    PathPrompt(napi_env env, GtkEntry* entry) : DesktopPromise(env), entry(entry) {}
    GtkEntry* entry;
  };
  auto* request = new PathPrompt(env, entry);
  const auto promise = request->value;
  g_signal_connect_data(dialog, "response", G_CALLBACK(+[](AdwMessageDialog*, const char* response, PathPrompt* request) {
    request->resolve(text(request->env, std::string_view(response) == "add"
        ? gtk_editable_get_text(GTK_EDITABLE(request->entry)) : ""));
  }), request, +[](void* user, GClosure*) { delete static_cast<PathPrompt*>(user); }, G_CONNECT_DEFAULT);
  gtk_window_present(GTK_WINDOW(dialog));
  gtk_widget_grab_focus(GTK_WIDGET(entry));
  g_main_context_wakeup(g_main_context_default());
  return promise;
}

const SecretSchema desktopPasswordSchema {
  "dev.one.DesktopPassword", SECRET_SCHEMA_NONE,
  {{"application", SECRET_SCHEMA_ATTRIBUTE_STRING}, {"name", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr}}
};

napi_value desktopPasswords(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  const auto& desktop = static_cast<Host*>(call.owner)->desktop();
  auto* app = G_APPLICATION(gtk_window_get_application(desktop.window()));
  const auto* appId = g_application_get_application_id(app);
  const auto action = call.string(0);
  const auto name = call.string(1);
  auto pending = std::make_unique<DesktopPromise>(env);
  const auto promise = pending->value;

  if (action == "list") {
    secret_password_search(&desktopPasswordSchema, SECRET_SEARCH_ALL, nullptr,
        [](GObject*, GAsyncResult* response, void* user) {
      std::unique_ptr<DesktopPromise> pending(static_cast<DesktopPromise*>(user));
      GError* error = nullptr;
      auto* matches = secret_password_search_finish(response, &error);
      if (error) {
        pending->fail(error->message);
        g_error_free(error);
      } else {
        napi_value names;
        napi_create_array(pending->env, &names);
        uint32_t index = 0;
        for (auto* item = matches; item; item = item->next) {
          auto* attrs = secret_retrievable_get_attributes(SECRET_RETRIEVABLE(item->data));
          if (auto* name = static_cast<const char*>(g_hash_table_lookup(attrs, "name")))
            napi_set_element(pending->env, names, index++, text(pending->env, name));
          g_hash_table_unref(attrs);
        }
        pending->resolve(names);
      }
      g_list_free_full(matches, g_object_unref);
    }, pending.release(), "application", appId, nullptr);
  } else if (action == "save" && !name.empty() && !call.string(2).empty()) {
    const auto password = call.string(2);
    secret_password_store(&desktopPasswordSchema, SECRET_COLLECTION_DEFAULT, name.c_str(), password.c_str(), nullptr,
        [](GObject*, GAsyncResult* response, void* user) {
      std::unique_ptr<DesktopPromise> pending(static_cast<DesktopPromise*>(user));
      GError* error = nullptr;
      const bool saved = secret_password_store_finish(response, &error);
      if (error) {
        pending->fail(error->message);
        g_error_free(error);
      } else if (!saved) {
        pending->fail("Password was not saved");
      } else {
        pending->resolve(boolean(pending->env, true));
      }
    }, pending.release(), "application", appId, "name", name.c_str(), nullptr);
  } else if (action == "delete" && !name.empty()) {
    secret_password_clear(&desktopPasswordSchema, nullptr,
        [](GObject*, GAsyncResult* response, void* user) {
      std::unique_ptr<DesktopPromise> pending(static_cast<DesktopPromise*>(user));
      GError* error = nullptr;
      const bool removed = secret_password_clear_finish(response, &error);
      if (error) {
        pending->fail(error->message);
        g_error_free(error);
      } else {
        pending->resolve(boolean(pending->env, removed));
      }
    }, pending.release(), "application", appId, "name", name.c_str(), nullptr);
  } else {
    pending->fail("Invalid password request");
  }
  g_main_context_wakeup(g_main_context_default());
  return promise;
}

napi_value pickDocuments(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& desktop = static_cast<Host*>(call.owner)->desktop();
  uint32_t length = 0;
  bool multiple = false;
  if (call.size != 2 || napi_get_array_length(env, call.args[0], &length) != napi_ok ||
      napi_get_value_bool(env, call.args[1], &multiple) != napi_ok)
    return reject(env, "invalid document picker options");
  struct Pick : DesktopPromise {
    Pick(napi_env env, bool multiple) : DesktopPromise(env), multiple(multiple) {}
    bool multiple;
  };
  auto request = std::make_unique<Pick>(env, multiple);
  const auto promise = request->value;
  auto* dialog = gtk_file_dialog_new();
  auto* filter = gtk_file_filter_new();
  for (uint32_t i = 0; i < length; ++i) {
    napi_value value;
    napi_get_element(env, call.args[0], i, &value);
    const auto mime = optionalText(env, value);
    if (mime) gtk_file_filter_add_mime_type(filter, mime->c_str());
  }
  gtk_file_dialog_set_default_filter(dialog, filter);
  g_object_unref(filter);
  const auto finish = +[](GObject* object, GAsyncResult* response, void* user) {
    std::unique_ptr<Pick> request(static_cast<Pick*>(user));
    const auto env = request->env;
    auto* dialog = GTK_FILE_DIALOG(object);
    GError* error = nullptr;
    auto* many = request->multiple ? gtk_file_dialog_open_multiple_finish(dialog, response, &error) : nullptr;
    auto* one = request->multiple ? nullptr : gtk_file_dialog_open_finish(dialog, response, &error);
    if (error) {
      if (g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
        napi_value result;
        napi_get_null(env, &result);
        request->resolve(result);
      } else {
        request->fail(error->message);
      }
      g_error_free(error);
      return;
    }
    const uint32_t count = many ? g_list_model_get_n_items(many) : 1;
    napi_value results;
    napi_create_array_with_length(env, count, &results);
    for (uint32_t i = 0; i < count; ++i) {
      auto* file = many ? G_FILE(g_list_model_get_item(many, i)) : one;
      auto* uri = g_file_get_uri(file);
      auto* name = g_file_get_basename(file);
      napi_value entry;
      napi_create_object(env, &entry);
      napi_set_named_property(env, entry, "uri", text(env, uri));
      napi_set_named_property(env, entry, "name", text(env, name));
      napi_set_element(env, results, i, entry);
      g_free(uri);
      g_free(name);
      g_object_unref(file);
    }
    g_clear_object(&many);
    request->resolve(results);
  };
  if (multiple) gtk_file_dialog_open_multiple(dialog, desktop.window(), nullptr, finish, request.release());
  else gtk_file_dialog_open(dialog, desktop.window(), nullptr, finish, request.release());
  g_object_unref(dialog);
  g_main_context_wakeup(g_main_context_default());
  return promise;
}

napi_value imageSize(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  const auto bytes = call.array<uint8_t>(0, napi_uint8_array);
  auto* encoded = g_bytes_new_static(bytes.data(), bytes.size());
  GError* error = nullptr;
  auto* image = gdk_texture_new_from_bytes(encoded, &error);
  g_bytes_unref(encoded);
  if (!image) {
    reject(env, error->message);
    g_error_free(error);
    return nullptr;
  }
  napi_value result;
  napi_create_array_with_length(env, 2, &result);
  napi_set_element(env, result, 0, number(env, gdk_texture_get_width(image)));
  napi_set_element(env, result, 1, number(env, gdk_texture_get_height(image)));
  g_object_unref(image);
  return result;
}

napi_value value(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& desktop = static_cast<Host*>(call.owner)->desktop();
  auto* core = desktop.core();
  if (!core) return reject(env, "the core value host has closed");
  const auto op = call.string(0);

  if (const auto result = peach::napiMotionValue(env, op, call)) return *result;
  auto& paths = static_cast<Host*>(call.owner)->paths;
  if (const auto result = peach::napiDomSvg(env, op, call, paths)) return *result;
  if (op == "svgContent" && call.size == 3) {
    ValueHost host(env);
    host.widget = GTK_WIDGET(desktop.window());
    std::vector<double> words;
    std::string error;
    if (!peach_vector::svg::PropRenderer(host, paths, words, error)
             .render({env, call.args[1]}, {env, call.args[2]}))
      return host.failed() ? nullptr : text(env, error);
    return typedArray<uint8_t>(env, napi_uint8_array,
        {reinterpret_cast<const uint8_t*>(words.data()), words.size() * sizeof(double)});
  }
  return peach::napiCoreValue(env, core, op, {call.args.data(), call.size});
}

napi_value setColorScheme(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  const auto scheme = call.string(0);
  auto color = ADW_COLOR_SCHEME_DEFAULT;
  if (scheme == "light") color = ADW_COLOR_SCHEME_FORCE_LIGHT;
  if (scheme == "dark") color = ADW_COLOR_SCHEME_FORCE_DARK;
  adw_style_manager_set_color_scheme(adw_style_manager_get_default(), color);
  return nullptr;
}

napi_value close(napi_env env, napi_callback_info info) {
  const Call call(env, info);
  auto& host = *static_cast<Host*>(call.owner);
  host.audio.clear();
  host.closeRequested = true;
  if (host.waiting) g_main_context_wakeup(g_main_context_default());
  else host.finishClosing();
  return nullptr;
}

int iterate(
    void* vm, void (*acquire)(void*), void (*release)(void*)) {
  if (!embeddedHost || !embeddedHost->running()) return 0;
  auto& host = *embeddedHost;
  auto* context = g_main_context_default();
  if (!g_main_context_acquire(context)) return -1;
  int priority, timeout, count;
  g_main_context_prepare(context, &priority);
  static std::vector<GPollFD> descriptors;
  for (;;) {
    count = g_main_context_query(context, priority, &timeout, descriptors.data(), descriptors.size());
    if (size_t(count) <= descriptors.size()) break;
    descriptors.resize(count);
  }
  const int ready = g_poll(descriptors.data(), count, timeout);
  if (ready < 0 && errno != EINTR) {
    g_main_context_release(context);
    return -1;
  }
  acquire(vm);
  napi_handle_scope scope;
  if (napi_open_handle_scope(host.env, &scope) != napi_ok) {
    g_main_context_release(context);
    release(vm);
    return -1;
  }
  host.waiting = true;
  if (g_main_context_check(context, priority, descriptors.data(), count))
    g_main_context_dispatch(context);
  g_main_context_release(context);
  host.waiting = false;
  host.finishClosing();
  bool failed = false;
  napi_is_exception_pending(host.env, &failed);
  if (failed) {
    napi_value error;
    napi_get_and_clear_last_exception(host.env, &error);
    napi_value message;
    if (napi_coerce_to_string(host.env, error, &message) == napi_ok) {
      if (const auto printed = optionalText(host.env, message))
        std::fprintf(stderr, "%s\n", printed->c_str());
    }
  }
  napi_close_handle_scope(host.env, scope);
  release(vm);
  return failed ? -1 : int(host.running());
}

}  // namespace

extern "C" __attribute__((visibility("default"))) const Addon* peach_linux_bind(
    const Runtime* runtime) {
  if (!runtime) {
    embeddedFrameArmed = false;
    if (embeddedHost) embeddedHost->application.disconnectRuntime();
  }
  embeddedRuntime = runtime;
  static const Addon addon{
      [](bool armed) {
        embeddedFrameArmed = armed;
        if (embeddedHost) embeddedHost->application.armFrame(armed);
      },
      [](double) {
        bool delivered = false;
        if (embeddedHost) embeddedHost->visitWindows([&](Host::Window& window) {
          if (!window.hasPendingEvents()) return;
          window.notifyFrame = false;
          const Host::Scope selected(window);
          embeddedHost->emit(window.onEvents, {});
          delivered = true;
        });
        return delivered;
      },
      [](double time, bool& appEvents) {
        double nextDue = NAN;
        if (embeddedHost) embeddedHost->visitWindows([&](Host::Window& window) {
          const double due = window.desktop.advance(time);
          nextDue = std::fmin(nextDue, due);
          appEvents |= window.hasPendingEvents();
        });
        return nextDue;
      },
      iterate,
      {peach_frame_set_mode, peach_frame_begin_tick, peach_frame_answer, peach_frame_end_present,
       peach::clearFrameClock}};
  return &addon;
}

napi_value install(napi_env env, napi_value exports) {
  if (!embeddedRuntime) return reject(env, "Linux host runtime is unavailable");
  auto* host = new Host(env);
  embeddedHost = host;
  host->application.runtime = embeddedRuntime;
  host->application.armFrame(embeddedFrameArmed);
  napi_set_instance_data(env, host, [](napi_env, void* data, void*) {
    embeddedHost = nullptr;
    delete static_cast<Host*>(data);
  }, nullptr);
  const std::pair<const char*, napi_callback> operations[] = {
      {"start", start}, {"operate", operate}, {"hostCall", hostCall}, {"commit", apply},
      {"desktopWindow", desktopWindow},
      {"value", value}, {"requestFrame", requestFrame}, {"resourceReady", resourceReady}, {"openLink", openLink},
      {"attachRoot", attachRoot}, {"headlessFrame", headlessFrame}, {"headlessSnapshot", headlessSnapshot},
      {"sendNotification", sendNotification}, {"withdrawNotification", withdrawNotification},
      {"readClipboard", readClipboard}, {"writeClipboard", writeClipboard}, {"pickDocuments", pickDocuments},
      {"desktopPasswords", desktopPasswords}, {"promptAttachmentPath", promptAttachmentPath},
      {"setColorScheme", setColorScheme}, {"imageSize", imageSize}, {"close", close}};
  for (const auto& [name, callback] : operations) {
    napi_value fn;
    napi_create_function(env, name, NAPI_AUTO_LENGTH, callback, host, &fn);
    napi_set_named_property(env, exports, name, fn);
  }
  peach::gi::install(env, exports);
  return exports;
}

}  // namespace peach::linux_host

NAPI_MODULE(peach_linux, peach::linux_host::install)
