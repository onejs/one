// the WebGPU JavaScript API on Dawn native, installed into a standalone JSContext.
// covers the surface CanvasKit Graphite's emscripten glue and Peach's compositor use.
#ifdef __APPLE__
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <CoreVideo/CoreVideo.h>
#include <CommonCrypto/CommonDigest.h>
#include "../apple/CanvasSurface.h"
#include "webgpu_jsc.h"
#else
#include "webgpu_host_jsc.h"
#include <android/log.h>
#endif
#include <dawn/native/DawnNative.h>
#include <webgpu/webgpu_cpp.h>
#include "../native/JscHeldValues.h"
#include "dawn_cache.h"
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <mutex>
#include <vector>

#if !PEACH_WEBGPU_HOST_LAYERS
dawn::platform::Platform* PeachDawnPlatform();
#endif

namespace {

thread_local JSGlobalContextRef G;
thread_local wgpu::Instance gInstance;
// the host's hook that runs a block on the realm's thread as a task of its own. dawn completes every future
// and reports every error spontaneously, on whichever thread finishes the work, and the javascript side
// crosses back through this hook, so the gpu's own completions wake the realm and nothing polls dawn
thread_local PeachWebGPUPost gPost;
thread_local std::function<void(WGPUDevice)> gBeforeDeviceDestroy;
// a host that composites the realm's canvases on its own device hands that device to every requestDevice,
// so a canvas frame is already on the compositor's queue
thread_local wgpu::Device gSharedDevice;

struct DrawingBuffer;

enum class K { GPU, Adapter, Device, Queue, Buffer, Texture, TextureView, Sampler, BindGroup, BindGroupLayout, PipelineLayout, ShaderModule, RenderPipeline, ComputePipeline, CommandEncoder, CommandBuffer, RenderPassEncoder, ComputePass, RenderBundleEncoder, RenderBundle, QuerySet, Canvas, COUNT };

// per-type wrappers keep hot per-frame handles (views, encoders, passes, bind groups) at 16 bytes
// with one handle destructor, instead of carrying canvas/device std::functions on every wrapper.
struct Obj {
  K kind;
  explicit Obj(K k) : kind(k) {}
};
template <class T> struct HandleObj : Obj {
  T handle;
  explicit HandleObj(K k, T h = {}) : Obj(k), handle(std::move(h)) {}
};
struct Deferred;
struct DeviceObj : Obj {
  wgpu::Device device;
  JSObjectRef wrapper = nullptr;
  JSObjectRef listeners = nullptr;
  Deferred* loss = nullptr;
  bool borrowed = false;
  bool destroyed = false;
  std::atomic<unsigned> pendingPipelines{0};
  DeviceObj() : Obj(K::Device) {}
};
struct QueueObj : Obj {
  wgpu::Queue queue;
  wgpu::Device device;
  QueueObj(wgpu::Queue q, wgpu::Device d) : Obj(K::Queue), queue(std::move(q)), device(std::move(d)) {}
};
struct MappedViews {
  struct Range { JSObjectRef bytes; size_t offset, size; uint8_t* data; bool copyBack; };
  JSObjectRef weak, list;
  std::vector<Range> ranges;
};
struct BufferObj : Obj {
  bool writable = false;
  wgpu::Buffer buffer;
  WGPUDevice device = nullptr;
  uint64_t size = 0, usage = 0;
  Deferred* pending = nullptr;
  std::unique_ptr<MappedViews> views;
  BufferObj() : Obj(K::Buffer) {}
};
struct TextureObj : Obj {
  wgpu::Texture texture;
  uint64_t usage = 0;
  // a canvas drawing buffer in an IOSurface (canvasSurfaceTexture); null for an ordinary texture
  std::shared_ptr<DrawingBuffer> drawing;
  wgpu::TextureView defaultView;
  uint32_t width = 0, height = 0, depth = 1, mips = 1, samples = 1;
  wgpu::TextureFormat format = wgpu::TextureFormat::Undefined;
  wgpu::TextureDimension dim = wgpu::TextureDimension::e2D;
  bool borrowed = false;
  TextureObj() : Obj(K::Texture) {}
};
struct CanvasObj : Obj {
  wgpu::Device device;
  wgpu::Surface surface;
  JSObjectRef current = nullptr;
  bool configured = false;
#ifdef __APPLE__
  CAMetalLayer* layer = nil;
#endif
  wgpu::SurfaceConfiguration config{};
  uint32_t width = 0, height = 0;
  uint64_t usage = 0;
  wgpu::TextureFormat format = wgpu::TextureFormat::Undefined;
  std::function<WGPUTexture(bool)> acquire;
  std::function<bool()> present;
  std::function<void(WGPUDevice, WGPUTexture, bool)> presentHTML;
  std::function<void(WGPUDevice)> clearHTML;
  std::function<bool(uint32_t*, uint32_t*)> dimensions;
  PeachWebGPUTask requestFrame;
  bool pendingLayerFrame = false, presentableLayerFrame = false;
  CanvasObj() : Obj(K::Canvas) {}
};
static_assert(sizeof(HandleObj<wgpu::TextureView>) == 16, "hot WebGPU handle wrappers must stay 16 bytes");

// canvases holding an unpresented texture; the host presents them at the end of each task
thread_local std::vector<std::pair<JSObjectRef, CanvasObj*>> gPendingPresent, gPendingLayerPresent;
// keep listeners through the last queued uncaptured error, before the device loss task
thread_local std::unordered_map<WGPUDevice, DeviceObj*> gDevices;

thread_local JSClassRef gClasses[(int)K::COUNT];
thread_local JSObjectRef gClassProtos[(int)K::COUNT];
struct ClassDef {
  const char* name = nullptr;
  std::vector<JSStaticFunction>* fns = nullptr;
};
thread_local ClassDef gClassDefs[(int)K::COUNT];
thread_local JSObjectRef gErrorProtos[3];  // validation, out-of-memory, internal

template <class... Args>
void logGPU(const char* format, Args... args) {
#ifdef __APPLE__
  NSLog([NSString stringWithUTF8String:format], args...);
#else
  __android_log_print(ANDROID_LOG_ERROR, "One", format, args...);
#endif
}

// ---------- small helpers ----------
JSStringRef S(const char* s) {
  // never destroyed: realm threads keep calling in while exit() runs static destructors
  static thread_local auto& cache = *new std::unordered_map<const char*, JSStringRef>();
  auto it = cache.find(s);
  if (it != cache.end()) return it->second;
  JSStringRef r = JSStringCreateWithUTF8CString(s);
  cache[s] = r;
  return r;
}
thread_local uint64_t gKeyEpoch = 1;
thread_local std::vector<JSValueRef> gProtectedKeys;
thread_local JSValueRef gUndef = nullptr;
thread_local JSValueRef gNull = nullptr;
struct ActiveHandleSlot {
  JSObjectRef obj = nullptr;
  void* handle = nullptr;
};
// perf: remember validated handles across draws without rooting buffers or taking
// the JS lock on eviction. finalizers can run off-thread, before an address is reused.
template <class H, size_t N> struct HandleCache {
  static_assert((N & (N - 1)) == 0, "HandleCache size must be power of two");
  inline static std::atomic<uint64_t> epochs[N]{};
  struct Entry { uintptr_t key; uint64_t epoch; H handle; };
  Entry entries[N]{};
  static inline size_t slotOf(JSValueRef v) {
    const uintptr_t word = reinterpret_cast<uintptr_t>(v) >> 5;
    return (word ^ (word >> 11)) & (N - 1);
  }
  static void retire(JSObjectRef v) { ++epochs[slotOf(v)]; }
  bool lookup(JSValueRef v, H* out) const {
    const size_t i = slotOf(v);
    const auto& entry = entries[i];
    if (!v || entry.key != reinterpret_cast<uintptr_t>(v) || entry.epoch != epochs[i]) return false;
    *out = entry.handle;
    return true;
  }
  void insert(JSValueRef v, H h) {
    const size_t i = slotOf(v);
    entries[i] = {reinterpret_cast<uintptr_t>(v), epochs[i], h};
  }
  void clear() { std::memset(entries, 0, sizeof(entries)); }
};
thread_local JSObjectRef gCachedDeviceVal = nullptr;
thread_local WGPUDevice gCachedDeviceHandle = nullptr;
thread_local ActiveHandleSlot gCachedQueue;
thread_local ActiveHandleSlot gActiveEnc;
thread_local ActiveHandleSlot gActivePass;
thread_local HandleCache<WGPUBuffer, 1024> gBufferCache;
thread_local HandleCache<WGPUBindGroup, 256> gBindGroupCache;
thread_local HandleCache<WGPURenderPipeline, 128> gPipelineCache;
inline void setActiveSlot(JSGlobalContextRef ctx, ActiveHandleSlot& slot, JSObjectRef obj, void* handle) {
  if (slot.obj == obj) { slot.handle = handle; return; }
  if (slot.obj && ctx) JSValueUnprotect(ctx, slot.obj);
  slot.obj = obj;
  slot.handle = handle;
  if (obj && ctx) JSValueProtect(ctx, obj);
}
inline void clearActiveSlot(JSGlobalContextRef ctx, ActiveHandleSlot& slot) {
  if (slot.obj && ctx) JSValueUnprotect(ctx, slot.obj);
  slot.obj = nullptr;
  slot.handle = nullptr;
}
void installRangeOwners(JSGlobalContextRef c);
inline void initContextConsts(JSGlobalContextRef ctx) {
  gUndef = JSValueMakeUndefined(ctx);
  gNull = JSValueMakeNull(ctx);
  installRangeOwners(ctx);
}
inline bool isNullish(JSValueRef v) {
  return !v || (gUndef && (v == gUndef || v == gNull));
}
inline JSValueRef internKey(JSContextRef c, const char* lit, uint64_t& epoch, JSValueRef& slot) {
  if (epoch == gKeyEpoch && slot) return slot;
  JSValueRef v = JSValueMakeString(c, S(lit));
  if (G) {
    JSValueProtect(G, v);
    gProtectedKeys.push_back(v);
    slot = v;
    epoch = gKeyEpoch;
  }
  return v;
}
#define KSTR(lit) ([&]() -> JSValueRef { \
  static thread_local uint64_t e = 0; \
  static thread_local JSValueRef v = nullptr; \
  return internKey(c, lit, e, v); \
}())
JSValueRef U(JSContextRef c) { return gUndef ? gUndef : JSValueMakeUndefined(c); }
bool undef(JSContextRef c, JSValueRef v) {
  if (isNullish(v)) return true;
  JSType t = JSValueGetType(c, v);
  return t == kJSTypeUndefined || t == kJSTypeNull;
}
inline JSValueRef getObj(JSContextRef c, JSObjectRef o, JSValueRef k) {
  return JSObjectGetPropertyForKey(c, o, k, nullptr);
}
JSValueRef get(JSContextRef c, JSValueRef o, const char* k) {
  if (isNullish(o) || !JSValueIsObject(c, o)) return U(c);
  return JSObjectGetProperty(c, (JSObjectRef)o, S(k), nullptr);
}
JSValueRef at(JSContextRef c, JSValueRef o, unsigned i) { return JSObjectGetPropertyAtIndex(c, (JSObjectRef)o, i, nullptr); }
unsigned len(JSContextRef c, JSValueRef o) {
  if (isNullish(o) || !JSValueIsObject(c, o)) return 0;
  return (unsigned)JSValueToNumber(c, getObj(c, (JSObjectRef)o, KSTR("length")), nullptr);
}
double num(JSContextRef c, JSValueRef v, double d = 0) {
  if (isNullish(v)) return d;
  JSType t = JSValueGetType(c, v);
  return (t == kJSTypeUndefined || t == kJSTypeNull) ? d : JSValueToNumber(c, v, nullptr);
}
bool boolean(JSContextRef c, JSValueRef v, bool d = false) {
  if (isNullish(v)) return d;
  JSType t = JSValueGetType(c, v);
  return (t == kJSTypeUndefined || t == kJSTypeNull) ? d : JSValueToBoolean(c, v);
}
std::string str(JSContextRef c, JSValueRef v) {
  if (undef(c, v)) return {};
  JSStringRef s = JSValueToStringCopy(c, v, nullptr);
  size_t n = JSStringGetMaximumUTF8CStringSize(s);
  std::string out(n, '\0');
  out.resize(JSStringGetUTF8CString(s, out.data(), n) - 1);
  JSStringRelease(s);
  return out;
}
JSValueRef jstr(JSContextRef c, const std::string& s) {
  JSStringRef r = JSStringCreateWithUTF8CString(s.c_str());
  JSValueRef v = JSValueMakeString(c, r);
  JSStringRelease(r);
  return v;
}
Obj* P(JSContextRef c, JSValueRef v) {
  if (isNullish(v) || !JSValueIsObject(c, v)) return nullptr;
  return (Obj*)JSObjectGetPrivate((JSObjectRef)v);
}
template <class T> constexpr K kindOf() {
  if constexpr (std::is_same_v<T, DeviceObj>) return K::Device;
  else if constexpr (std::is_same_v<T, QueueObj>) return K::Queue;
  else if constexpr (std::is_same_v<T, BufferObj>) return K::Buffer;
  else if constexpr (std::is_same_v<T, TextureObj>) return K::Texture;
  else if constexpr (std::is_same_v<T, CanvasObj>) return K::Canvas;
  else if constexpr (std::is_same_v<T, wgpu::Adapter>) return K::Adapter;
  else if constexpr (std::is_same_v<T, wgpu::TextureView>) return K::TextureView;
  else if constexpr (std::is_same_v<T, wgpu::Sampler>) return K::Sampler;
  else if constexpr (std::is_same_v<T, wgpu::BindGroup>) return K::BindGroup;
  else if constexpr (std::is_same_v<T, wgpu::BindGroupLayout>) return K::BindGroupLayout;
  else if constexpr (std::is_same_v<T, wgpu::PipelineLayout>) return K::PipelineLayout;
  else if constexpr (std::is_same_v<T, wgpu::ShaderModule>) return K::ShaderModule;
  else if constexpr (std::is_same_v<T, wgpu::RenderPipeline>) return K::RenderPipeline;
  else if constexpr (std::is_same_v<T, wgpu::ComputePipeline>) return K::ComputePipeline;
  else if constexpr (std::is_same_v<T, wgpu::CommandEncoder>) return K::CommandEncoder;
  else if constexpr (std::is_same_v<T, wgpu::CommandBuffer>) return K::CommandBuffer;
  else if constexpr (std::is_same_v<T, wgpu::RenderPassEncoder>) return K::RenderPassEncoder;
  else if constexpr (std::is_same_v<T, wgpu::ComputePassEncoder>) return K::ComputePass;
  else if constexpr (std::is_same_v<T, wgpu::RenderBundleEncoder>) return K::RenderBundleEncoder;
  else if constexpr (std::is_same_v<T, wgpu::RenderBundle>) return K::RenderBundle;
  else if constexpr (std::is_same_v<T, wgpu::QuerySet>) return K::QuerySet;
}
template <class T> T* asObj(JSContextRef c, JSValueRef v) {
  Obj* o = P(c, v);
  return o && o->kind == kindOf<T>() ? static_cast<T*>(o) : nullptr;
}
template <class T> T& handleOf(Obj* o) { return static_cast<HandleObj<T>*>(o)->handle; }
template <class T> T handleVal(JSContextRef c, JSValueRef v) {
  Obj* o = P(c, v);
  return o && o->kind == kindOf<T>() ? static_cast<HandleObj<T>*>(o)->handle : T{};
}
wgpu::TextureView textureViewOf(Obj* o) {
  if (!o) return {};
  if (o->kind == K::TextureView) return handleOf<wgpu::TextureView>(o);
  if (o->kind != K::Texture) return {};
  auto* t = static_cast<TextureObj*>(o);
  if (!t->defaultView && t->texture) t->defaultView = t->texture.CreateView();
  return t->defaultView;
}
template <class T> JSObjectRef wrapHandle(JSContextRef c, K k, T h) {
  auto* o = new HandleObj<T>(k, std::move(h));
  JSObjectRef obj = JSObjectMake(c, gClasses[(int)k], o);
  if (gClassProtos[(int)k]) JSObjectSetPrototype(c, obj, gClassProtos[(int)k]);
  return obj;
}
JSObjectRef wrap(JSContextRef c, Obj* o) {
  JSObjectRef obj = JSObjectMake(c, gClasses[(int)o->kind], o);
  if (gClassProtos[(int)o->kind]) JSObjectSetPrototype(c, obj, gClassProtos[(int)o->kind]);
  return obj;
}
JSValueRef throwErr(JSContextRef c, JSValueRef* exc, const std::string& m) {
  JSValueRef msg = jstr(c, m);
  *exc = JSObjectMakeError(c, 1, &msg, nullptr);
  return U(c);
}
void set(JSContextRef c, JSObjectRef o, const char* k, JSValueRef v) { JSObjectSetProperty(c, o, S(k), v, kJSPropertyAttributeNone, nullptr); }
wgpu::StringView sv(const std::string& s) { return wgpu::StringView(s.data(), s.size()); }

template <class E, size_t N> struct EnumMap {
  std::pair<const char*, E> entries[N];
  E operator()(JSContextRef c, JSValueRef v, E d) const {
    if (undef(c, v)) return d;
    JSStringRef s = JSValueToStringCopy(c, v, nullptr);
    char buf[64];
    const size_t maxBytes = JSStringGetMaximumUTF8CStringSize(s);
    if (maxBytes <= sizeof(buf)) {
      const size_t written = JSStringGetUTF8CString(s, buf, sizeof(buf));
      JSStringRelease(s);
      const size_t len = written > 0 ? written - 1 : 0;
      for (const auto& [k, e] : entries) {
        if (buf[0] == k[0] && std::strncmp(buf, k, len) == 0 && k[len] == '\0') return e;
      }
      logGPU("webgpu: unknown enum %s", buf);
      return d;
    }
    std::string key(maxBytes, '\0');
    key.resize(JSStringGetUTF8CString(s, key.data(), maxBytes) - 1);
    JSStringRelease(s);
    for (const auto& [k, e] : entries) if (key == k) return e;
    logGPU("webgpu: unknown enum %s", key.c_str());
    return d;
  }
  std::string name(E e) const {
    for (const auto& [k, v] : entries) if (v == e) return k;
    return "";
  }
};

template <class E, size_t N>
constexpr EnumMap<E, N> makeEnumMap(const std::pair<const char*, E> (&list)[N]) {
  EnumMap<E, N> map{};
  for (size_t i = 0; i < N; ++i) map.entries[i] = list[i];
  return map;
}

using TF = wgpu::TextureFormat;
// constexpr tables avoid static initializers before main and stay valid during exit()
constexpr auto kFormat = makeEnumMap<TF>({
  {"r8unorm", TF::R8Unorm}, {"r8snorm", TF::R8Snorm}, {"r8uint", TF::R8Uint}, {"r8sint", TF::R8Sint},
  {"r16uint", TF::R16Uint}, {"r16sint", TF::R16Sint}, {"r16float", TF::R16Float}, {"r16unorm", TF::R16Unorm},
  {"rg8unorm", TF::RG8Unorm}, {"rg8snorm", TF::RG8Snorm}, {"rg8uint", TF::RG8Uint}, {"rg8sint", TF::RG8Sint},
  {"r32float", TF::R32Float}, {"r32uint", TF::R32Uint}, {"r32sint", TF::R32Sint},
  {"rg16uint", TF::RG16Uint}, {"rg16sint", TF::RG16Sint}, {"rg16float", TF::RG16Float}, {"rg16unorm", TF::RG16Unorm},
  {"rgba8unorm", TF::RGBA8Unorm}, {"rgba8unorm-srgb", TF::RGBA8UnormSrgb}, {"rgba8snorm", TF::RGBA8Snorm},
  {"rgba8uint", TF::RGBA8Uint}, {"rgba8sint", TF::RGBA8Sint}, {"bgra8unorm", TF::BGRA8Unorm}, {"bgra8unorm-srgb", TF::BGRA8UnormSrgb},
  {"rgb10a2uint", TF::RGB10A2Uint}, {"rgb10a2unorm", TF::RGB10A2Unorm}, {"rg11b10ufloat", TF::RG11B10Ufloat}, {"rgb9e5ufloat", TF::RGB9E5Ufloat},
  {"rg32float", TF::RG32Float}, {"rg32uint", TF::RG32Uint}, {"rg32sint", TF::RG32Sint},
  {"rgba16uint", TF::RGBA16Uint}, {"rgba16sint", TF::RGBA16Sint}, {"rgba16float", TF::RGBA16Float}, {"rgba16unorm", TF::RGBA16Unorm},
  {"rgba32float", TF::RGBA32Float}, {"rgba32uint", TF::RGBA32Uint}, {"rgba32sint", TF::RGBA32Sint},
  {"stencil8", TF::Stencil8}, {"depth16unorm", TF::Depth16Unorm}, {"depth24plus", TF::Depth24Plus},
  {"depth24plus-stencil8", TF::Depth24PlusStencil8}, {"depth32float", TF::Depth32Float}, {"depth32float-stencil8", TF::Depth32FloatStencil8},
  {"bc1-rgba-unorm", TF::BC1RGBAUnorm}, {"bc1-rgba-unorm-srgb", TF::BC1RGBAUnormSrgb}, {"bc2-rgba-unorm", TF::BC2RGBAUnorm},
  {"bc2-rgba-unorm-srgb", TF::BC2RGBAUnormSrgb}, {"bc3-rgba-unorm", TF::BC3RGBAUnorm}, {"bc3-rgba-unorm-srgb", TF::BC3RGBAUnormSrgb},
  {"bc4-r-unorm", TF::BC4RUnorm}, {"bc4-r-snorm", TF::BC4RSnorm}, {"bc5-rg-unorm", TF::BC5RGUnorm}, {"bc5-rg-snorm", TF::BC5RGSnorm},
  {"bc6h-rgb-ufloat", TF::BC6HRGBUfloat}, {"bc6h-rgb-float", TF::BC6HRGBFloat}, {"bc7-rgba-unorm", TF::BC7RGBAUnorm},
  {"bc7-rgba-unorm-srgb", TF::BC7RGBAUnormSrgb}, {"etc2-rgb8unorm", TF::ETC2RGB8Unorm}, {"etc2-rgb8unorm-srgb", TF::ETC2RGB8UnormSrgb},
  {"etc2-rgb8a1unorm", TF::ETC2RGB8A1Unorm}, {"etc2-rgb8a1unorm-srgb", TF::ETC2RGB8A1UnormSrgb},
  {"etc2-rgba8unorm", TF::ETC2RGBA8Unorm}, {"etc2-rgba8unorm-srgb", TF::ETC2RGBA8UnormSrgb}, {"eac-r11unorm", TF::EACR11Unorm},
  {"eac-r11snorm", TF::EACR11Snorm}, {"eac-rg11unorm", TF::EACRG11Unorm}, {"eac-rg11snorm", TF::EACRG11Snorm},
  {"astc-4x4-unorm", TF::ASTC4x4Unorm}, {"astc-4x4-unorm-srgb", TF::ASTC4x4UnormSrgb}, {"astc-5x4-unorm", TF::ASTC5x4Unorm},
  {"astc-5x4-unorm-srgb", TF::ASTC5x4UnormSrgb}, {"astc-5x5-unorm", TF::ASTC5x5Unorm}, {"astc-5x5-unorm-srgb", TF::ASTC5x5UnormSrgb},
  {"astc-6x5-unorm", TF::ASTC6x5Unorm}, {"astc-6x5-unorm-srgb", TF::ASTC6x5UnormSrgb}, {"astc-6x6-unorm", TF::ASTC6x6Unorm},
  {"astc-6x6-unorm-srgb", TF::ASTC6x6UnormSrgb}, {"astc-8x5-unorm", TF::ASTC8x5Unorm}, {"astc-8x5-unorm-srgb", TF::ASTC8x5UnormSrgb},
  {"astc-8x6-unorm", TF::ASTC8x6Unorm}, {"astc-8x6-unorm-srgb", TF::ASTC8x6UnormSrgb}, {"astc-8x8-unorm", TF::ASTC8x8Unorm},
  {"astc-8x8-unorm-srgb", TF::ASTC8x8UnormSrgb}, {"astc-10x5-unorm", TF::ASTC10x5Unorm},
  {"astc-10x5-unorm-srgb", TF::ASTC10x5UnormSrgb}, {"astc-10x6-unorm", TF::ASTC10x6Unorm},
  {"astc-10x6-unorm-srgb", TF::ASTC10x6UnormSrgb}, {"astc-10x8-unorm", TF::ASTC10x8Unorm},
  {"astc-10x8-unorm-srgb", TF::ASTC10x8UnormSrgb}, {"astc-10x10-unorm", TF::ASTC10x10Unorm},
  {"astc-10x10-unorm-srgb", TF::ASTC10x10UnormSrgb}, {"astc-12x10-unorm", TF::ASTC12x10Unorm},
  {"astc-12x10-unorm-srgb", TF::ASTC12x10UnormSrgb}, {"astc-12x12-unorm", TF::ASTC12x12Unorm},
  {"astc-12x12-unorm-srgb", TF::ASTC12x12UnormSrgb}});
constexpr auto kTexDim = makeEnumMap<wgpu::TextureDimension>({{"1d", wgpu::TextureDimension::e1D}, {"2d", wgpu::TextureDimension::e2D}, {"3d", wgpu::TextureDimension::e3D}});
constexpr auto kViewDim = makeEnumMap<wgpu::TextureViewDimension>({{"1d", wgpu::TextureViewDimension::e1D}, {"2d", wgpu::TextureViewDimension::e2D}, {"2d-array", wgpu::TextureViewDimension::e2DArray}, {"cube", wgpu::TextureViewDimension::Cube}, {"cube-array", wgpu::TextureViewDimension::CubeArray}, {"3d", wgpu::TextureViewDimension::e3D}});
constexpr auto kAspect = makeEnumMap<wgpu::TextureAspect>({{"all", wgpu::TextureAspect::All}, {"stencil-only", wgpu::TextureAspect::StencilOnly}, {"depth-only", wgpu::TextureAspect::DepthOnly},
  // dawn's multiplanar plane views, which imported camera textures need; web WebGPU has no plane aspects
  {"plane0-only", wgpu::TextureAspect::Plane0Only}, {"plane1-only", wgpu::TextureAspect::Plane1Only}});
constexpr auto kAddress = makeEnumMap<wgpu::AddressMode>({{"clamp-to-edge", wgpu::AddressMode::ClampToEdge}, {"repeat", wgpu::AddressMode::Repeat}, {"mirror-repeat", wgpu::AddressMode::MirrorRepeat}});
constexpr auto kFilter = makeEnumMap<wgpu::FilterMode>({{"nearest", wgpu::FilterMode::Nearest}, {"linear", wgpu::FilterMode::Linear}});
constexpr auto kMipFilter = makeEnumMap<wgpu::MipmapFilterMode>({{"nearest", wgpu::MipmapFilterMode::Nearest}, {"linear", wgpu::MipmapFilterMode::Linear}});
constexpr auto kCompare = makeEnumMap<wgpu::CompareFunction>({{"never", wgpu::CompareFunction::Never}, {"less", wgpu::CompareFunction::Less}, {"equal", wgpu::CompareFunction::Equal}, {"less-equal", wgpu::CompareFunction::LessEqual}, {"greater", wgpu::CompareFunction::Greater}, {"not-equal", wgpu::CompareFunction::NotEqual}, {"greater-equal", wgpu::CompareFunction::GreaterEqual}, {"always", wgpu::CompareFunction::Always}});
constexpr auto kBlendFactor = makeEnumMap<wgpu::BlendFactor>({{"zero", wgpu::BlendFactor::Zero}, {"one", wgpu::BlendFactor::One}, {"src", wgpu::BlendFactor::Src}, {"one-minus-src", wgpu::BlendFactor::OneMinusSrc}, {"src-alpha", wgpu::BlendFactor::SrcAlpha}, {"one-minus-src-alpha", wgpu::BlendFactor::OneMinusSrcAlpha}, {"dst", wgpu::BlendFactor::Dst}, {"one-minus-dst", wgpu::BlendFactor::OneMinusDst}, {"dst-alpha", wgpu::BlendFactor::DstAlpha}, {"one-minus-dst-alpha", wgpu::BlendFactor::OneMinusDstAlpha}, {"src-alpha-saturated", wgpu::BlendFactor::SrcAlphaSaturated}, {"constant", wgpu::BlendFactor::Constant}, {"one-minus-constant", wgpu::BlendFactor::OneMinusConstant}, {"src1", wgpu::BlendFactor::Src1}, {"one-minus-src1", wgpu::BlendFactor::OneMinusSrc1}, {"src1-alpha", wgpu::BlendFactor::Src1Alpha}, {"one-minus-src1-alpha", wgpu::BlendFactor::OneMinusSrc1Alpha}});
constexpr auto kBlendOp = makeEnumMap<wgpu::BlendOperation>({{"add", wgpu::BlendOperation::Add}, {"subtract", wgpu::BlendOperation::Subtract}, {"reverse-subtract", wgpu::BlendOperation::ReverseSubtract}, {"min", wgpu::BlendOperation::Min}, {"max", wgpu::BlendOperation::Max}});
constexpr auto kTopology = makeEnumMap<wgpu::PrimitiveTopology>({{"point-list", wgpu::PrimitiveTopology::PointList}, {"line-list", wgpu::PrimitiveTopology::LineList}, {"line-strip", wgpu::PrimitiveTopology::LineStrip}, {"triangle-list", wgpu::PrimitiveTopology::TriangleList}, {"triangle-strip", wgpu::PrimitiveTopology::TriangleStrip}});
constexpr auto kIndex = makeEnumMap<wgpu::IndexFormat>({{"uint16", wgpu::IndexFormat::Uint16}, {"uint32", wgpu::IndexFormat::Uint32}});
constexpr auto kFront = makeEnumMap<wgpu::FrontFace>({{"ccw", wgpu::FrontFace::CCW}, {"cw", wgpu::FrontFace::CW}});
constexpr auto kCull = makeEnumMap<wgpu::CullMode>({{"none", wgpu::CullMode::None}, {"front", wgpu::CullMode::Front}, {"back", wgpu::CullMode::Back}});
constexpr auto kStencil = makeEnumMap<wgpu::StencilOperation>({{"keep", wgpu::StencilOperation::Keep}, {"zero", wgpu::StencilOperation::Zero}, {"replace", wgpu::StencilOperation::Replace}, {"invert", wgpu::StencilOperation::Invert}, {"increment-clamp", wgpu::StencilOperation::IncrementClamp}, {"decrement-clamp", wgpu::StencilOperation::DecrementClamp}, {"increment-wrap", wgpu::StencilOperation::IncrementWrap}, {"decrement-wrap", wgpu::StencilOperation::DecrementWrap}});
using VF = wgpu::VertexFormat;
constexpr auto kVertex = makeEnumMap<VF>({{"uint8x2", VF::Uint8x2}, {"uint8x4", VF::Uint8x4}, {"sint8x2", VF::Sint8x2}, {"sint8x4", VF::Sint8x4}, {"unorm8x2", VF::Unorm8x2}, {"unorm8x4", VF::Unorm8x4}, {"snorm8x2", VF::Snorm8x2}, {"snorm8x4", VF::Snorm8x4}, {"uint16x2", VF::Uint16x2}, {"uint16x4", VF::Uint16x4}, {"sint16x2", VF::Sint16x2}, {"sint16x4", VF::Sint16x4}, {"unorm16x2", VF::Unorm16x2}, {"unorm16x4", VF::Unorm16x4}, {"snorm16x2", VF::Snorm16x2}, {"snorm16x4", VF::Snorm16x4}, {"float16x2", VF::Float16x2}, {"float16x4", VF::Float16x4}, {"float32", VF::Float32}, {"float32x2", VF::Float32x2}, {"float32x3", VF::Float32x3}, {"float32x4", VF::Float32x4}, {"uint32", VF::Uint32}, {"uint32x2", VF::Uint32x2}, {"uint32x3", VF::Uint32x3}, {"uint32x4", VF::Uint32x4}, {"sint32", VF::Sint32}, {"sint32x2", VF::Sint32x2}, {"sint32x3", VF::Sint32x3}, {"sint32x4", VF::Sint32x4}, {"unorm10-10-10-2", VF::Unorm10_10_10_2}, {"uint8", VF::Uint8}, {"unorm8", VF::Unorm8}, {"uint16", VF::Uint16}, {"unorm16", VF::Unorm16}, {"float16", VF::Float16}, {"unorm8x4-bgra", VF::Unorm8x4BGRA}});
constexpr auto kStep = makeEnumMap<wgpu::VertexStepMode>({{"vertex", wgpu::VertexStepMode::Vertex}, {"instance", wgpu::VertexStepMode::Instance}});
constexpr auto kLoad = makeEnumMap<wgpu::LoadOp>({{"clear", wgpu::LoadOp::Clear}, {"load", wgpu::LoadOp::Load}});
constexpr auto kStore = makeEnumMap<wgpu::StoreOp>({{"store", wgpu::StoreOp::Store}, {"discard", wgpu::StoreOp::Discard}});
// direct_webgpu.cpp reuses permanent JS string values from its enum table; caching protected
// pointers avoids JSLock + string comparison on every render pass, view, and texture copy
template <class E, size_t Slots = 4> struct FastEnumCache {
  uint64_t epoch = 0;
  size_t count = 0;
  JSValueRef vals[Slots] = {};
  E results[Slots] = {};
  template <size_t N>
  E lookup(JSContextRef c, JSValueRef v, const EnumMap<E, N>& map, E d) {
    if (isNullish(v)) return d;
    if (epoch != gKeyEpoch) { epoch = gKeyEpoch; count = 0; }
    for (size_t i = 0; i < count; ++i)
      if (vals[i] == v) return results[i];
    E out = map(c, v, d);
    if (G && count < Slots && JSValueGetType(c, v) == kJSTypeString) {
      JSValueProtect(G, v);
      gProtectedKeys.push_back(v);
      vals[count] = v;
      results[count] = out;
      ++count;
    }
    return out;
  }
};
wgpu::LoadOp fastLoadOp(JSContextRef c, JSValueRef v, wgpu::LoadOp d) {
  static thread_local FastEnumCache<wgpu::LoadOp, 4> cache;
  return cache.lookup(c, v, kLoad, d);
}
wgpu::StoreOp fastStoreOp(JSContextRef c, JSValueRef v, wgpu::StoreOp d) {
  static thread_local FastEnumCache<wgpu::StoreOp, 4> cache;
  return cache.lookup(c, v, kStore, d);
}
wgpu::TextureAspect fastAspect(JSContextRef c, JSValueRef v, wgpu::TextureAspect d) {
  static thread_local FastEnumCache<wgpu::TextureAspect, 4> cache;
  return cache.lookup(c, v, kAspect, d);
}
wgpu::TextureViewDimension fastViewDim(JSContextRef c, JSValueRef v, wgpu::TextureViewDimension d) {
  static thread_local FastEnumCache<wgpu::TextureViewDimension, 4> cache;
  return cache.lookup(c, v, kViewDim, d);
}
wgpu::TextureFormat fastFormat(JSContextRef c, JSValueRef v, wgpu::TextureFormat d) {
  static thread_local FastEnumCache<wgpu::TextureFormat, 8> cache;
  return cache.lookup(c, v, kFormat, d);
}
wgpu::TextureDimension fastTexDim(JSContextRef c, JSValueRef v, wgpu::TextureDimension d) {
  static thread_local FastEnumCache<wgpu::TextureDimension, 4> cache;
  return cache.lookup(c, v, kTexDim, d);
}
wgpu::IndexFormat fastIndexFormat(JSContextRef c, JSValueRef v, wgpu::IndexFormat d) {
  static thread_local FastEnumCache<wgpu::IndexFormat, 4> cache;
  return cache.lookup(c, v, kIndex, d);
}
wgpu::VertexFormat fastVertexFormat(JSContextRef c, JSValueRef v, wgpu::VertexFormat d) {
  static thread_local FastEnumCache<wgpu::VertexFormat, 16> cache;
  return cache.lookup(c, v, kVertex, d);
}
wgpu::VertexStepMode fastStepMode(JSContextRef c, JSValueRef v, wgpu::VertexStepMode d) {
  static thread_local FastEnumCache<wgpu::VertexStepMode, 4> cache;
  return cache.lookup(c, v, kStep, d);
}
wgpu::PrimitiveTopology fastTopology(JSContextRef c, JSValueRef v, wgpu::PrimitiveTopology d) {
  static thread_local FastEnumCache<wgpu::PrimitiveTopology, 6> cache;
  return cache.lookup(c, v, kTopology, d);
}
wgpu::FrontFace fastFrontFace(JSContextRef c, JSValueRef v, wgpu::FrontFace d) {
  static thread_local FastEnumCache<wgpu::FrontFace, 4> cache;
  return cache.lookup(c, v, kFront, d);
}
wgpu::CullMode fastCullMode(JSContextRef c, JSValueRef v, wgpu::CullMode d) {
  static thread_local FastEnumCache<wgpu::CullMode, 4> cache;
  return cache.lookup(c, v, kCull, d);
}
wgpu::CompareFunction fastCompare(JSContextRef c, JSValueRef v, wgpu::CompareFunction d) {
  static thread_local FastEnumCache<wgpu::CompareFunction, 8> cache;
  return cache.lookup(c, v, kCompare, d);
}
wgpu::StencilOperation fastStencil(JSContextRef c, JSValueRef v, wgpu::StencilOperation d) {
  static thread_local FastEnumCache<wgpu::StencilOperation, 8> cache;
  return cache.lookup(c, v, kStencil, d);
}
wgpu::BlendOperation fastBlendOp(JSContextRef c, JSValueRef v, wgpu::BlendOperation d) {
  static thread_local FastEnumCache<wgpu::BlendOperation, 6> cache;
  return cache.lookup(c, v, kBlendOp, d);
}
wgpu::BlendFactor fastBlendFactor(JSContextRef c, JSValueRef v, wgpu::BlendFactor d) {
  static thread_local FastEnumCache<wgpu::BlendFactor, 16> cache;
  return cache.lookup(c, v, kBlendFactor, d);
}
wgpu::AddressMode fastAddress(JSContextRef c, JSValueRef v, wgpu::AddressMode d) {
  static thread_local FastEnumCache<wgpu::AddressMode, 4> cache;
  return cache.lookup(c, v, kAddress, d);
}
wgpu::FilterMode fastFilter(JSContextRef c, JSValueRef v, wgpu::FilterMode d) {
  static thread_local FastEnumCache<wgpu::FilterMode, 4> cache;
  return cache.lookup(c, v, kFilter, d);
}
wgpu::MipmapFilterMode fastMipFilter(JSContextRef c, JSValueRef v, wgpu::MipmapFilterMode d) {
  static thread_local FastEnumCache<wgpu::MipmapFilterMode, 4> cache;
  return cache.lookup(c, v, kMipFilter, d);
}
constexpr auto kBufBind = makeEnumMap<wgpu::BufferBindingType>({{"uniform", wgpu::BufferBindingType::Uniform}, {"storage", wgpu::BufferBindingType::Storage}, {"read-only-storage", wgpu::BufferBindingType::ReadOnlyStorage}});
constexpr auto kSampBind = makeEnumMap<wgpu::SamplerBindingType>({{"filtering", wgpu::SamplerBindingType::Filtering}, {"non-filtering", wgpu::SamplerBindingType::NonFiltering}, {"comparison", wgpu::SamplerBindingType::Comparison}});
constexpr auto kSampleType = makeEnumMap<wgpu::TextureSampleType>({{"float", wgpu::TextureSampleType::Float}, {"unfilterable-float", wgpu::TextureSampleType::UnfilterableFloat}, {"depth", wgpu::TextureSampleType::Depth}, {"sint", wgpu::TextureSampleType::Sint}, {"uint", wgpu::TextureSampleType::Uint}});
constexpr auto kStorageAccess = makeEnumMap<wgpu::StorageTextureAccess>({{"write-only", wgpu::StorageTextureAccess::WriteOnly}, {"read-only", wgpu::StorageTextureAccess::ReadOnly}, {"read-write", wgpu::StorageTextureAccess::ReadWrite}});
constexpr auto kQuery = makeEnumMap<wgpu::QueryType>({{"occlusion", wgpu::QueryType::Occlusion}, {"timestamp", wgpu::QueryType::Timestamp}});
constexpr auto kErrorFilter = makeEnumMap<wgpu::ErrorFilter>({{"validation", wgpu::ErrorFilter::Validation}, {"out-of-memory", wgpu::ErrorFilter::OutOfMemory}, {"internal", wgpu::ErrorFilter::Internal}});
constexpr auto kAlpha = makeEnumMap<wgpu::CompositeAlphaMode>({{"opaque", wgpu::CompositeAlphaMode::Opaque}, {"premultiplied", wgpu::CompositeAlphaMode::Premultiplied}});
wgpu::BufferBindingType fastBufBind(JSContextRef c, JSValueRef v, wgpu::BufferBindingType d) {
  static thread_local FastEnumCache<wgpu::BufferBindingType, 4> cache;
  return cache.lookup(c, v, kBufBind, d);
}
wgpu::SamplerBindingType fastSampBind(JSContextRef c, JSValueRef v, wgpu::SamplerBindingType d) {
  static thread_local FastEnumCache<wgpu::SamplerBindingType, 4> cache;
  return cache.lookup(c, v, kSampBind, d);
}
wgpu::TextureSampleType fastSampleType(JSContextRef c, JSValueRef v, wgpu::TextureSampleType d) {
  static thread_local FastEnumCache<wgpu::TextureSampleType, 6> cache;
  return cache.lookup(c, v, kSampleType, d);
}
wgpu::StorageTextureAccess fastStorageAccess(JSContextRef c, JSValueRef v, wgpu::StorageTextureAccess d) {
  static thread_local FastEnumCache<wgpu::StorageTextureAccess, 4> cache;
  return cache.lookup(c, v, kStorageAccess, d);
}

// ---------- promises ----------
// settled in a task the future's completion posts; a closed realm runs none, and its close frees what
// is still unsettled
struct Deferred { JSObjectRef resolve, reject, buffer = nullptr; };
thread_local std::unordered_set<Deferred*> gUnsettled;
JSObjectRef makePromise(JSContextRef c, Deferred** out) {
  JSObjectRef res, rej;
  JSObjectRef p = JSObjectMakeDeferredPromise(c, &res, &rej, nullptr);
  JSValueProtect(c, res); JSValueProtect(c, rej);
  *out = new Deferred{res, rej};
  gUnsettled.insert(*out);
  return p;
}
void releaseDeferred(JSGlobalContextRef c, Deferred* d) {
  if (d->buffer) JSValueUnprotect(c, d->buffer);
  JSValueUnprotect(c, d->resolve);
  JSValueUnprotect(c, d->reject);
  delete d;
}
void settle(Deferred* d, bool ok, JSValueRef v) {
  gUnsettled.erase(d);
  JSObjectCallAsFunction(G, ok ? d->resolve : d->reject, nullptr, 1, &v, nullptr);
  releaseDeferred(G, d);
}
JSValueRef errorValue(const std::string& m) { JSValueRef msg = jstr(G, m); return JSObjectMakeError(G, 1, &msg, nullptr); }

#define FN(name) JSValueRef name(JSContextRef c, JSObjectRef, JSObjectRef self, size_t argc, const JSValueRef argv[], JSValueRef* exc)
#define ARG(i) ((i) < argc ? argv[i] : JSValueMakeUndefined(c))
#define SELF ((Obj*)JSObjectGetPrivate(self))
#define SELF_AS(T) ((T*)JSObjectGetPrivate(self))
#define SELF_H(T) (((HandleObj<T>*)JSObjectGetPrivate(self))->handle)

// ---------- shared descriptor readers ----------
wgpu::Extent3D extent(JSContextRef c, JSValueRef v) {
  wgpu::Extent3D e{};
  if (!v || !JSValueIsObject(c, v)) return e;
  JSObjectRef o = (JSObjectRef)v;
  if (JSValueIsArray(c, v)) {
    unsigned n = (unsigned)JSValueToNumber(c, getObj(c, o, KSTR("length")), nullptr);
    e.width = (uint32_t)num(c, at(c, v, 0));
    e.height = n > 1 ? (uint32_t)num(c, at(c, v, 1)) : 1;
    e.depthOrArrayLayers = n > 2 ? (uint32_t)num(c, at(c, v, 2)) : 1;
  } else {
    e.width = (uint32_t)num(c, getObj(c, o, KSTR("width")));
    e.height = (uint32_t)num(c, getObj(c, o, KSTR("height")), 1);
    e.depthOrArrayLayers = (uint32_t)num(c, getObj(c, o, KSTR("depthOrArrayLayers")), 1);
  }
  return e;
}
wgpu::Origin3D origin(JSContextRef c, JSValueRef v) {
  wgpu::Origin3D o{};
  if (!v || !JSValueIsObject(c, v)) return o;
  JSObjectRef obj = (JSObjectRef)v;
  if (JSValueIsArray(c, v)) {
    unsigned n = (unsigned)JSValueToNumber(c, getObj(c, obj, KSTR("length")), nullptr);
    o.x = n > 0 ? (uint32_t)num(c, at(c, v, 0)) : 0; o.y = n > 1 ? (uint32_t)num(c, at(c, v, 1)) : 0; o.z = n > 2 ? (uint32_t)num(c, at(c, v, 2)) : 0;
  } else {
    o.x = (uint32_t)num(c, getObj(c, obj, KSTR("x"))); o.y = (uint32_t)num(c, getObj(c, obj, KSTR("y"))); o.z = (uint32_t)num(c, getObj(c, obj, KSTR("z")));
  }
  return o;
}
wgpu::Color color(JSContextRef c, JSValueRef v) {
  if (!v || !JSValueIsObject(c, v)) return {0, 0, 0, 0};
  if (JSValueIsArray(c, v)) return {num(c, at(c, v, 0)), num(c, at(c, v, 1)), num(c, at(c, v, 2)), num(c, at(c, v, 3))};
  JSObjectRef o = (JSObjectRef)v;
  return {num(c, getObj(c, o, KSTR("r"))), num(c, getObj(c, o, KSTR("g"))), num(c, getObj(c, o, KSTR("b"))), num(c, getObj(c, o, KSTR("a")))};
}
wgpu::TexelCopyTextureInfo texCopy(JSContextRef c, JSValueRef v) {
  wgpu::TexelCopyTextureInfo t{};
  if (isNullish(v) || !JSValueIsObject(c, v)) return t;
  JSObjectRef o = (JSObjectRef)v;
  t.texture = asObj<TextureObj>(c, getObj(c, o, KSTR("texture")))->texture;
  t.mipLevel = (uint32_t)num(c, getObj(c, o, KSTR("mipLevel")));
  t.origin = origin(c, getObj(c, o, KSTR("origin")));
  t.aspect = fastAspect(c, getObj(c, o, KSTR("aspect")), wgpu::TextureAspect::All);
  return t;
}
wgpu::TexelCopyBufferLayout bufLayout(JSContextRef c, JSValueRef v) {
  wgpu::TexelCopyBufferLayout l{};
  if (!v || !JSValueIsObject(c, v)) return l;
  JSObjectRef o = (JSObjectRef)v;
  l.offset = (uint64_t)num(c, getObj(c, o, KSTR("offset")));
  JSValueRef bpr = getObj(c, o, KSTR("bytesPerRow")), rpi = getObj(c, o, KSTR("rowsPerImage"));
  l.bytesPerRow = undef(c, bpr) ? wgpu::kCopyStrideUndefined : (uint32_t)JSValueToNumber(c, bpr, nullptr);
  l.rowsPerImage = undef(c, rpi) ? wgpu::kCopyStrideUndefined : (uint32_t)JSValueToNumber(c, rpi, nullptr);
  return l;
}
wgpu::TexelCopyBufferInfo bufCopy(JSContextRef c, JSValueRef v) {
  wgpu::TexelCopyBufferInfo b{};
  if (!v || !JSValueIsObject(c, v)) return b;
  b.layout = bufLayout(c, v);
  b.buffer = asObj<BufferObj>(c, getObj(c, (JSObjectRef)v, KSTR("buffer")))->buffer;
  return b;
}
// bytes view of an ArrayBuffer or ArrayBufferView
uint8_t* arrayBytes(JSContextRef c, JSObjectRef object, bool buffer);
uint8_t* bytesOf(JSContextRef c, JSValueRef v, size_t* outLen, size_t* elemSize) {
  JSObjectRef o = (JSObjectRef)v;
  JSTypedArrayType t = JSValueGetTypedArrayType(c, v, nullptr);
  if (t == kJSTypedArrayTypeArrayBuffer) {
    *outLen = JSObjectGetArrayBufferByteLength(c, o, nullptr); *elemSize = 1;
    return arrayBytes(c, o, true);
  }
  if (t == kJSTypedArrayTypeNone) { *outLen = 0; return nullptr; }
  uint8_t* base = arrayBytes(c, o, false);
  *outLen = JSObjectGetTypedArrayByteLength(c, o, nullptr);
  size_t n = JSObjectGetTypedArrayLength(c, o, nullptr);
  *elemSize = n ? *outLen / n : 1;
  return base + JSObjectGetTypedArrayByteOffset(c, o, nullptr);
}

// ---------- GPU / adapter / device ----------
JSObjectRef featuresObject(JSContextRef c, const std::vector<std::string>& names) {
  JSValueRef arr[64]; size_t n = 0;
  for (auto& s : names) if (n < 64) arr[n++] = jstr(c, s);
  JSObjectRef a = JSObjectMakeArray(c, n, arr, nullptr);
  JSValueRef ctorArgs[] = {a};
  JSObjectRef setCtor = (JSObjectRef)JSObjectGetProperty(c, JSContextGetGlobalObject(c), S("Set"), nullptr);
  return JSObjectCallAsConstructor(c, setCtor, 1, ctorArgs, nullptr);
}
JSObjectRef limitsObject(JSContextRef c, const wgpu::Limits& l) {
  JSObjectRef o = JSObjectMake(c, nullptr, nullptr);
#define L(k) set(c, o, #k, JSValueMakeNumber(c, (double)l.k))
  L(maxTextureDimension1D); L(maxTextureDimension2D); L(maxTextureDimension3D); L(maxTextureArrayLayers); L(maxBindGroups);
  L(maxBindGroupsPlusVertexBuffers); L(maxBindingsPerBindGroup); L(maxDynamicUniformBuffersPerPipelineLayout);
  L(maxDynamicStorageBuffersPerPipelineLayout); L(maxSampledTexturesPerShaderStage); L(maxSamplersPerShaderStage);
  L(maxStorageBuffersPerShaderStage); L(maxStorageTexturesPerShaderStage); L(maxUniformBuffersPerShaderStage);
  L(maxUniformBufferBindingSize); L(maxStorageBufferBindingSize); L(minUniformBufferOffsetAlignment);
  L(minStorageBufferOffsetAlignment); L(maxVertexBuffers); L(maxBufferSize); L(maxVertexAttributes);
  L(maxVertexBufferArrayStride); L(maxInterStageShaderVariables); L(maxColorAttachments);
  L(maxColorAttachmentBytesPerSample); L(maxComputeWorkgroupStorageSize); L(maxComputeInvocationsPerWorkgroup);
  L(maxComputeWorkgroupSizeX); L(maxComputeWorkgroupSizeY); L(maxComputeWorkgroupSizeZ); L(maxComputeWorkgroupsPerDimension);
#undef L
  return o;
}
const std::vector<std::pair<const char*, wgpu::FeatureName>>& kFeatures = *new std::vector<std::pair<const char*, wgpu::FeatureName>>{
  {"core-features-and-limits", wgpu::FeatureName::CoreFeaturesAndLimits},
  {"depth-clip-control", wgpu::FeatureName::DepthClipControl}, {"depth32float-stencil8", wgpu::FeatureName::Depth32FloatStencil8},
  {"timestamp-query", wgpu::FeatureName::TimestampQuery}, {"texture-compression-bc", wgpu::FeatureName::TextureCompressionBC},
  {"texture-compression-etc2", wgpu::FeatureName::TextureCompressionETC2}, {"texture-compression-astc", wgpu::FeatureName::TextureCompressionASTC},
  {"indirect-first-instance", wgpu::FeatureName::IndirectFirstInstance}, {"shader-f16", wgpu::FeatureName::ShaderF16},
  {"rg11b10ufloat-renderable", wgpu::FeatureName::RG11B10UfloatRenderable}, {"bgra8unorm-storage", wgpu::FeatureName::BGRA8UnormStorage},
  {"float32-filterable", wgpu::FeatureName::Float32Filterable}, {"dual-source-blending", wgpu::FeatureName::DualSourceBlending}};
// what PeachWebGPUImportIOSurface needs: dawn's own features, never web features, so device.features omits them
constexpr wgpu::FeatureName kSurfaceFeatures[] = {wgpu::FeatureName::SharedTextureMemoryIOSurface,
  wgpu::FeatureName::SharedFenceMTLSharedEvent, wgpu::FeatureName::DawnMultiPlanarFormats};

JSObjectRef adapterValue(const wgpu::Adapter& adapter) {
  JSObjectRef a = wrapHandle(G, K::Adapter, adapter);
  std::vector<std::string> names;
  for (auto& [n, f] : kFeatures) if (adapter.HasFeature(f)) names.push_back(n);
  set(G, a, "features", featuresObject(G, names));
  wgpu::Limits lim{}; adapter.GetLimits(&lim);
  set(G, a, "limits", limitsObject(G, lim));
  JSObjectRef info = JSObjectMake(G, nullptr, nullptr);
  wgpu::AdapterInfo ai{}; adapter.GetInfo(&ai);
  set(G, info, "vendor", jstr(G, std::string(ai.vendor.data, ai.vendor.length)));
  set(G, info, "architecture", jstr(G, std::string(ai.architecture.data, ai.architecture.length)));
  set(G, info, "device", jstr(G, std::string(ai.device.data, ai.device.length)));
  set(G, info, "description", jstr(G, std::string(ai.description.data, ai.description.length)));
  set(G, info, "subgroupMinSize", JSValueMakeNumber(G, ai.subgroupMinSize));
  set(G, info, "subgroupMaxSize", JSValueMakeNumber(G, ai.subgroupMaxSize));
  set(G, info, "isFallbackAdapter", JSValueMakeBoolean(G, ai.adapterType == wgpu::AdapterType::CPU));
  set(G, a, "info", info);
  return a;
}

FN(gpuRequestAdapter) {
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  if (gSharedDevice) {
    gPost([d, adapter = gSharedDevice.GetAdapter()] { settle(d, true, adapterValue(adapter)); });
    return p;
  }
  wgpu::RequestAdapterOptions opts{};
  opts.powerPreference = wgpu::PowerPreference::HighPerformance;
#ifdef __APPLE__
  opts.backendType = wgpu::BackendType::Metal;
#else
  opts.backendType = wgpu::BackendType::Vulkan;
#endif
  gInstance.RequestAdapter(&opts, wgpu::CallbackMode::AllowSpontaneous,
    [d, post = gPost](wgpu::RequestAdapterStatus status, wgpu::Adapter adapter, wgpu::StringView) { post([d, status, adapter] {
      settle(d, true, status == wgpu::RequestAdapterStatus::Success ? adapterValue(adapter) : JSValueMakeNull(G));
    }); });
  return p;
}
FN(gpuPreferredFormat) { return jstr(c, "bgra8unorm"); }

void dispatchUncaptured(WGPUDevice device, const std::string& message) {
  auto it = gDevices.find(device);
  if (it == gDevices.end()) return;
  auto* dev = it->second;
  unsigned n = len(G, dev->listeners);
  if (!n) logGPU("webgpu uncaptured error: %s", message.c_str());
  JSObjectRef ev = JSObjectMake(G, nullptr, nullptr);
  JSObjectRef err = JSObjectMake(G, nullptr, nullptr);
  set(G, err, "message", jstr(G, message));
  set(G, ev, "error", err);
  JSValueRef arg = ev;
  for (unsigned i = 0; i < n; i++) JSObjectCallAsFunction(G, (JSObjectRef)at(G, dev->listeners, i), nullptr, 1, &arg, nullptr);
}

// a returned ArrayBuffer keeps its mapping alive, and vice versa. the device only needs
// weak references to find the remaining live views when it is destroyed.
struct RangeOwners {
  JSObjectRef links, set, lookup, drop, registry, watch, unwatch, weak, deref, transfer;
  std::unordered_map<JSObjectRef, WGPUDevice> buffers;
};
thread_local RangeOwners gRanges{};

FN(forgetMapping) {
  gRanges.buffers.erase((JSObjectRef)ARG(0));
  return U(c);
}
void installRangeOwners(JSGlobalContextRef c) {
  if (gRanges.links) return;
  auto global = JSContextGetGlobalObject(c);
  auto keep = [&](JSObjectRef o) {
    JSValueProtect(c, o);
    gProtectedKeys.push_back(o);
    return o;
  };
  auto& r = gRanges;
  r.links = keep(JSObjectCallAsConstructor(c, (JSObjectRef)get(c, global, "WeakMap"), 0, nullptr, nullptr));
  r.set = keep((JSObjectRef)get(c, r.links, "set"));
  r.lookup = keep((JSObjectRef)get(c, r.links, "get"));
  r.drop = keep((JSObjectRef)get(c, r.links, "delete"));
  JSValueRef cleanup = JSObjectMakeFunctionWithCallback(c, nullptr, forgetMapping);
  r.registry = keep(JSObjectCallAsConstructor(c, (JSObjectRef)get(c, global, "FinalizationRegistry"), 1, &cleanup, nullptr));
  r.watch = keep((JSObjectRef)get(c, r.registry, "register"));
  r.unwatch = keep((JSObjectRef)get(c, r.registry, "unregister"));
  r.weak = keep((JSObjectRef)get(c, global, "WeakRef"));
  r.deref = keep((JSObjectRef)get(c, get(c, r.weak, "prototype"), "deref"));
  r.transfer = keep((JSObjectRef)get(c, get(c, get(c, global, "ArrayBuffer"), "prototype"), "transfer"));
}

uint8_t* arrayBytes(JSContextRef c, JSObjectRef object, bool buffer) {
  auto& r = gRanges;
  if (!r.buffers.empty()) {
    // both JSCore bytes pointer APIs pin the store against detachment
    JSValueRef key = buffer ? object : JSObjectGetTypedArrayBuffer(c, object, nullptr);
    JSValueRef owner = JSObjectCallAsFunction(c, r.lookup, r.links, 1, &key, nullptr);
    if (!undef(c, owner)) {
      auto* b = (BufferObj*)JSObjectGetPrivate((JSObjectRef)owner);
      for (const auto& range : b->views->ranges)
        if (range.bytes == key && JSObjectGetArrayBufferByteLength(c, range.bytes, nullptr) == range.size)
          return range.data;
    }
  }
  return static_cast<uint8_t*>(buffer ? JSObjectGetArrayBufferBytesPtr(c, object, nullptr)
                                      : JSObjectGetTypedArrayBytesPtr(c, object, nullptr));
}

void finishViews(JSContextRef c, JSValueRef buffer, BufferObj* b, bool write) {
  auto views = std::move(b->views);
  if (!views) return;
  auto& r = gRanges;
  r.buffers.erase(views->weak);
  JSValueRef token = views->weak;
  JSObjectCallAsFunction(c, r.unwatch, r.registry, 1, &token, nullptr);
  JSValueRef zero = JSValueMakeNumber(c, 0);
  for (auto [bytes, offset, size, data, copyBack] : views->ranges) {
    JSValueRef entry = bytes;
    JSObjectCallAsFunction(c, r.drop, r.links, 1, &entry, nullptr);
    if (size && JSObjectGetArrayBufferByteLength(c, bytes, nullptr) != size) continue;
    if (write && copyBack && size) {
      if (void* dst = b->buffer.GetMappedRange(offset, size)) memcpy(dst, data, size);
    }
    JSObjectCallAsFunction(c, r.transfer, bytes, 1, &zero, nullptr);
  }
  JSObjectCallAsFunction(c, r.drop, r.links, 1, &buffer, nullptr);
}

void finishDeviceViews(WGPUDevice device) {
  auto& r = gRanges;
  for (auto it = r.buffers.begin(); it != r.buffers.end();) {
    if (it->second != device) { ++it; continue; }
    JSObjectRef weak = it->first;
    ++it;
    JSValueRef object = JSObjectCallAsFunction(G, r.deref, weak, 0, nullptr, nullptr);
    if (undef(G, object)) r.buffers.erase(weak);
    else finishViews(G, object, (BufferObj*)JSObjectGetPrivate((JSObjectRef)object), false);
  }
}

void destroyDevice(DeviceObj& device) {
  if (device.borrowed || device.destroyed) return;
  device.destroyed = true;
  finishDeviceViews(device.device.Get());
  for (auto* d : gUnsettled) if (d->buffer) {
    auto* b = static_cast<BufferObj*>(JSObjectGetPrivate(d->buffer));
    if (b->device == device.device.Get()) b->pending = nullptr;
  }
  // dawn destroys under the device mutex, but an async pipeline needs that same
  // mutex to finish. let the workers finish before entering Destroy.
  while (unsigned pending = device.pendingPipelines.load()) device.pendingPipelines.wait(pending);
  if (gBeforeDeviceDestroy) gBeforeDeviceDestroy(device.device.Get());
  device.device.Destroy();
}

void releaseDevice(JSGlobalContextRef ctx, DeviceObj* dev) {
  if (gCachedDeviceVal == dev->wrapper) {
    gCachedDeviceVal = nullptr;
    gCachedDeviceHandle = nullptr;
    clearActiveSlot(ctx, gCachedQueue);
  }
  JSValueUnprotect(ctx, dev->listeners);
  dev->listeners = nullptr;
  JSValueUnprotect(ctx, dev->wrapper);
}

void deviceLost(WGPUDevice device, wgpu::DeviceLostReason reason, const std::string& message) {
  auto it = gDevices.find(device);
  if (it == gDevices.end()) return;
  auto* dev = it->second;
  destroyDevice(*dev);
  Deferred* loss = dev->loss;
  gDevices.erase(it);
  releaseDevice(G, dev);
  JSObjectRef info = JSObjectMake(G, nullptr, nullptr);
  set(G, info, "reason", jstr(G, reason == wgpu::DeviceLostReason::Destroyed ? "destroyed" : "unknown"));
  set(G, info, "message", jstr(G, message));
  settle(loss, true, info);
}

JSObjectRef wrapDevice(JSGlobalContextRef c, const wgpu::Device& device, bool borrowed) {
  if (auto it = gDevices.find(device.Get()); it != gDevices.end()) return it->second->wrapper;
  auto* dev = new DeviceObj();
  dev->borrowed = borrowed;
  dev->device = device;
  JSObjectRef o = dev->wrapper = wrap(c, dev);
  dev->listeners = JSObjectMakeArray(c, 0, nullptr, nullptr);
  wgpu::Queue q = device.GetQueue();
  JSObjectRef qObj = wrap(c, new QueueObj(q, device));
  JSValueProtect(c, o);
  JSValueProtect(c, dev->listeners);
  gDevices.emplace(device.Get(), dev);
  gCachedDeviceVal = o;
  gCachedDeviceHandle = device.Get();
  setActiveSlot(c, gCachedQueue, qObj, q.Get());
  set(c, o, "queue", qObj);
  set(c, o, "lost", borrowed ? JSObjectMakeDeferredPromise(c, nullptr, nullptr, nullptr) : makePromise(c, &dev->loss));
  std::vector<std::string> names;
  for (auto& [n, f] : kFeatures) if (device.HasFeature(f)) names.push_back(n);
  set(c, o, "features", featuresObject(c, names));
  wgpu::Limits lim{}; device.GetLimits(&lim);
  set(c, o, "limits", limitsObject(c, lim));
  return o;
}

FN(adapterRequestDevice) {
  wgpu::Adapter adapter = SELF_H(wgpu::Adapter);
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  if (gSharedDevice) {
    gPost([d] { settle(d, true, wrapDevice(G, gSharedDevice, true)); });
    return p;
  }
  std::vector<wgpu::FeatureName> feats;
  JSValueRef req = get(c, ARG(0), "requiredFeatures");
  for (unsigned i = 0; i < len(c, req); i++) {
    std::string n = str(c, at(c, req, i));
    for (auto& [k, f] : kFeatures) if (n == k) feats.push_back(f);
  }
  // world compositor threads draw on the app's WebGPU device alongside JS queue writes
  if (adapter.HasFeature(wgpu::FeatureName::ImplicitDeviceSynchronization))
    feats.push_back(wgpu::FeatureName::ImplicitDeviceSynchronization);
  if (std::all_of(std::begin(kSurfaceFeatures), std::end(kSurfaceFeatures), [&](wgpu::FeatureName f) { return adapter.HasFeature(f); }))
    feats.insert(feats.end(), std::begin(kSurfaceFeatures), std::end(kSurfaceFeatures));
  wgpu::DeviceDescriptor desc{};
  // measurement switch only: PEACH_DAWN_SKIP_VALIDATION=1 shows how much of submit is dawn validation
  static const char* skip[] = {"skip_validation"};
  wgpu::DawnTogglesDescriptor toggles{};
  if (getenv("PEACH_DAWN_SKIP_VALIDATION")) { toggles.enabledToggleCount = 1; toggles.enabledToggles = skip; desc.nextInChain = &toggles; }
  wgpu::DawnCacheDeviceDescriptor cache{};
  peach::gpu::attachDawnCache(desc, cache);
  desc.requiredFeatureCount = feats.size(); desc.requiredFeatures = feats.data();
  // dawn drains the repeating error callback before invoking the one-shot loss callback
  auto post = std::make_shared<PeachWebGPUPost>(gPost);
  desc.SetUncapturedErrorCallback([](const wgpu::Device& device, wgpu::ErrorType, wgpu::StringView m, PeachWebGPUPost* post) {
    (*post)([device, message = std::string(m.data, m.length)] { dispatchUncaptured(device.Get(), message); });
  }, post.get());
  desc.SetDeviceLostCallback(wgpu::CallbackMode::AllowSpontaneous, [post](const wgpu::Device& device, wgpu::DeviceLostReason r, wgpu::StringView m) {
    if (!device) return;
    if (r != wgpu::DeviceLostReason::Destroyed) logGPU("webgpu device lost: %.*s", (int)m.length, m.data);
    (*post)([device, r, message = std::string(m.data, m.length)] { deviceLost(device.Get(), r, message); });
  });
  adapter.RequestDevice(&desc, wgpu::CallbackMode::AllowSpontaneous, [d, adapter, post](wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView m) {
    (*post)([d, status, device, msg = std::string(m.data, m.length)] {
      if (status != wgpu::RequestDeviceStatus::Success) { settle(d, false, errorValue(msg)); return; }
      settle(d, true, wrapDevice(G, device, false));
    });
  });
  return p;
}

FN(deviceAddEventListener) {
  auto* dev = SELF_AS(DeviceObj);
  if (dev->listeners && str(c, ARG(0)) == "uncapturederror") {
    JSValueRef fn = ARG(1);
    JSObjectRef push = (JSObjectRef)get(c, dev->listeners, "push");
    JSObjectCallAsFunction(c, push, dev->listeners, 1, &fn, nullptr);
  }
  return U(c);
}
FN(deviceRemoveEventListener) {
  auto* dev = SELF_AS(DeviceObj);
  if (dev->listeners && str(c, ARG(0)) == "uncapturederror") {
    unsigned n = len(c, dev->listeners);
    for (unsigned i = 0; i < n; i++) if (JSValueIsStrictEqual(c, at(c, dev->listeners, i), ARG(1))) {
      JSValueRef args[] = {JSValueMakeNumber(c, i), JSValueMakeNumber(c, 1)};
      JSObjectCallAsFunction(c, (JSObjectRef)get(c, dev->listeners, "splice"), dev->listeners, 2, args, nullptr);
      break;
    }
  }
  return U(c);
}
FN(deviceDestroy) { destroyDevice(*SELF_AS(DeviceObj)); return U(c); }
FN(devicePushErrorScope) { SELF_AS(DeviceObj)->device.PushErrorScope(kErrorFilter(c, ARG(0), wgpu::ErrorFilter::Validation)); return U(c); }
FN(devicePopErrorScope) {
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  SELF_AS(DeviceObj)->device.PopErrorScope(wgpu::CallbackMode::AllowSpontaneous, [d, post = gPost](wgpu::PopErrorScopeStatus s, wgpu::ErrorType type, wgpu::StringView m) {
    post([d, s, type, msg = std::string(m.data, m.length)] {
    if (s != wgpu::PopErrorScopeStatus::Success) { settle(d, false, errorValue("popErrorScope failed")); return; }
    if (type == wgpu::ErrorType::NoError) { settle(d, true, JSValueMakeNull(G)); return; }
    JSObjectRef e = JSObjectMake(G, nullptr, nullptr);
    int slot = type == wgpu::ErrorType::Validation ? 0 : type == wgpu::ErrorType::OutOfMemory ? 1 : 2;
    if (gErrorProtos[slot]) JSObjectSetPrototype(G, e, gErrorProtos[slot]);
    set(G, e, "message", jstr(G, msg));
    settle(d, true, e);
  }); });
  return p;
}
FN(shaderGetCompilationInfo) {
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  SELF_H(wgpu::ShaderModule).GetCompilationInfo(wgpu::CallbackMode::AllowSpontaneous, [d, post = gPost](wgpu::CompilationInfoRequestStatus s, const wgpu::CompilationInfo* info) {
    struct Msg { std::string text, type; uint64_t line, pos; };
    std::vector<Msg> items;
    if (s == wgpu::CompilationInfoRequestStatus::Success && info) {
      for (size_t i = 0; i < info->messageCount; i++) {
        const auto& m = info->messages[i];
        const char* t = m.type == wgpu::CompilationMessageType::Error ? "error"
          : m.type == wgpu::CompilationMessageType::Warning ? "warning" : "info";
        items.push_back({std::string(m.message.data, m.message.length), t, m.lineNum, m.linePos});
      }
    }
    post([d, items = std::move(items)] {
      peach::jsc::HeldValues arr(G, items.size());
      for (const auto& m : items) {
        JSObjectRef entry = JSObjectMake(G, nullptr, nullptr);
        set(G, entry, "message", jstr(G, m.text));
        set(G, entry, "type", jstr(G, m.type));
        set(G, entry, "lineNum", JSValueMakeNumber(G, (double)m.line));
        set(G, entry, "linePos", JSValueMakeNumber(G, (double)m.pos));
        arr.add(entry);
      }
      JSObjectRef out = JSObjectMake(G, nullptr, nullptr);
      set(G, out, "messages", JSObjectMakeArray(G, arr.size(), arr.data(), nullptr));
      settle(d, true, out);
    });
  });
  return p;
}

FN(deviceCreateBuffer) {
  JSValueRef d = ARG(0);
  wgpu::BufferDescriptor desc{};
  if (d && JSValueIsObject(c, d)) {
    JSObjectRef o = (JSObjectRef)d;
    desc.size = (uint64_t)num(c, getObj(c, o, KSTR("size")));
    desc.usage = (wgpu::BufferUsage)(uint64_t)num(c, getObj(c, o, KSTR("usage")));
    desc.mappedAtCreation = boolean(c, getObj(c, o, KSTR("mappedAtCreation")));
  }
  auto* o = new BufferObj();
  auto& device = SELF_AS(DeviceObj)->device;
  o->buffer = device.CreateBuffer(&desc);
  o->device = device.Get();
  o->writable = desc.mappedAtCreation;
  o->size = desc.size; o->usage = (uint64_t)desc.usage;
  return wrap(c, o);
}
FN(deviceCreateTexture) {
  JSValueRef d = ARG(0);
  wgpu::TextureDescriptor desc{};
  TF stackVF[4];
  std::vector<TF> heapVF;
  if (d && JSValueIsObject(c, d)) {
    JSObjectRef o = (JSObjectRef)d;
    desc.size = extent(c, getObj(c, o, KSTR("size")));
    desc.format = fastFormat(c, getObj(c, o, KSTR("format")), TF::RGBA8Unorm);
    desc.usage = (wgpu::TextureUsage)(uint64_t)num(c, getObj(c, o, KSTR("usage")));
    desc.dimension = fastTexDim(c, getObj(c, o, KSTR("dimension")), wgpu::TextureDimension::e2D);
    desc.mipLevelCount = (uint32_t)num(c, getObj(c, o, KSTR("mipLevelCount")), 1);
    desc.sampleCount = (uint32_t)num(c, getObj(c, o, KSTR("sampleCount")), 1);
    JSValueRef vf = getObj(c, o, KSTR("viewFormats"));
    const unsigned vfCount = len(c, vf);
    TF* viewFormats = vfCount <= 4 ? stackVF : (heapVF.resize(vfCount), heapVF.data());
    for (unsigned i = 0; i < vfCount; i++) viewFormats[i] = fastFormat(c, at(c, vf, i), TF::RGBA8Unorm);
    desc.viewFormatCount = vfCount; desc.viewFormats = vfCount ? viewFormats : nullptr;
  }
  auto* o = new TextureObj();
  o->texture = SELF_AS(DeviceObj)->device.CreateTexture(&desc);
  o->width = desc.size.width; o->height = desc.size.height; o->depth = desc.size.depthOrArrayLayers;
  o->format = desc.format; o->usage = (uint64_t)desc.usage; o->mips = desc.mipLevelCount; o->samples = desc.sampleCount; o->dim = desc.dimension;
  return wrap(c, o);
}
FN(deviceCreateSampler) {
  JSValueRef d = ARG(0);
  wgpu::SamplerDescriptor desc{};
  if (d && JSValueIsObject(c, d)) {
    JSObjectRef o = (JSObjectRef)d;
    desc.addressModeU = fastAddress(c, getObj(c, o, KSTR("addressModeU")), wgpu::AddressMode::ClampToEdge);
    desc.addressModeV = fastAddress(c, getObj(c, o, KSTR("addressModeV")), wgpu::AddressMode::ClampToEdge);
    desc.addressModeW = fastAddress(c, getObj(c, o, KSTR("addressModeW")), wgpu::AddressMode::ClampToEdge);
    desc.magFilter = fastFilter(c, getObj(c, o, KSTR("magFilter")), wgpu::FilterMode::Nearest);
    desc.minFilter = fastFilter(c, getObj(c, o, KSTR("minFilter")), wgpu::FilterMode::Nearest);
    desc.mipmapFilter = fastMipFilter(c, getObj(c, o, KSTR("mipmapFilter")), wgpu::MipmapFilterMode::Nearest);
    desc.lodMinClamp = (float)num(c, getObj(c, o, KSTR("lodMinClamp")), 0);
    desc.lodMaxClamp = (float)num(c, getObj(c, o, KSTR("lodMaxClamp")), 32);
    desc.compare = fastCompare(c, getObj(c, o, KSTR("compare")), wgpu::CompareFunction::Undefined);
    desc.maxAnisotropy = (uint16_t)num(c, getObj(c, o, KSTR("maxAnisotropy")), 1);
  }
  return wrapHandle(c, K::Sampler, SELF_AS(DeviceObj)->device.CreateSampler(&desc));
}
FN(deviceCreateBindGroupLayout) {
  JSValueRef d = ARG(0);
  if (!d || !JSValueIsObject(c, d)) return U(c);
  JSValueRef es = getObj(c, (JSObjectRef)d, KSTR("entries"));
  const unsigned entryCount = len(c, es);
  wgpu::BindGroupLayoutEntry stackEntries[8];
  std::vector<wgpu::BindGroupLayoutEntry> heapEntries;
  wgpu::BindGroupLayoutEntry* entries = entryCount <= 8 ? stackEntries : (heapEntries.resize(entryCount), heapEntries.data());
  for (unsigned i = 0; i < entryCount; i++) {
    JSValueRef e = at(c, es, i);
    if (!e || !JSValueIsObject(c, e)) continue;
    JSObjectRef eo = (JSObjectRef)e;
    auto& x = entries[i];
    x.binding = (uint32_t)num(c, getObj(c, eo, KSTR("binding")));
    x.visibility = (wgpu::ShaderStage)(uint64_t)num(c, getObj(c, eo, KSTR("visibility")));
    JSValueRef b = getObj(c, eo, KSTR("buffer")), s = getObj(c, eo, KSTR("sampler")), t = getObj(c, eo, KSTR("texture")), st = getObj(c, eo, KSTR("storageTexture"));
    if (!isNullish(b) && JSValueIsObject(c, b)) {
      JSObjectRef bo = (JSObjectRef)b;
      x.buffer.type = fastBufBind(c, getObj(c, bo, KSTR("type")), wgpu::BufferBindingType::Uniform);
      x.buffer.hasDynamicOffset = boolean(c, getObj(c, bo, KSTR("hasDynamicOffset")));
      x.buffer.minBindingSize = (uint64_t)num(c, getObj(c, bo, KSTR("minBindingSize")));
    }
    if (!isNullish(s) && JSValueIsObject(c, s))
      x.sampler.type = fastSampBind(c, getObj(c, (JSObjectRef)s, KSTR("type")), wgpu::SamplerBindingType::Filtering);
    if (!isNullish(t) && JSValueIsObject(c, t)) {
      JSObjectRef to = (JSObjectRef)t;
      x.texture.sampleType = fastSampleType(c, getObj(c, to, KSTR("sampleType")), wgpu::TextureSampleType::Float);
      x.texture.viewDimension = fastViewDim(c, getObj(c, to, KSTR("viewDimension")), wgpu::TextureViewDimension::e2D);
      x.texture.multisampled = boolean(c, getObj(c, to, KSTR("multisampled")));
    }
    if (!isNullish(st) && JSValueIsObject(c, st)) {
      JSObjectRef sto = (JSObjectRef)st;
      x.storageTexture.access = fastStorageAccess(c, getObj(c, sto, KSTR("access")), wgpu::StorageTextureAccess::WriteOnly);
      x.storageTexture.format = fastFormat(c, getObj(c, sto, KSTR("format")), TF::RGBA8Unorm);
      x.storageTexture.viewDimension = fastViewDim(c, getObj(c, sto, KSTR("viewDimension")), wgpu::TextureViewDimension::e2D);
    }
  }
  wgpu::BindGroupLayoutDescriptor desc{};
  desc.entryCount = entryCount; desc.entries = entries;
  return wrapHandle(c, K::BindGroupLayout, SELF_AS(DeviceObj)->device.CreateBindGroupLayout(&desc));
}
FN(deviceCreatePipelineLayout) {
  JSValueRef d = ARG(0);
  if (!d || !JSValueIsObject(c, d)) return U(c);
  JSValueRef ls = getObj(c, (JSObjectRef)d, KSTR("bindGroupLayouts"));
  const unsigned n = len(c, ls);
  wgpu::BindGroupLayout stackBgls[4];
  std::vector<wgpu::BindGroupLayout> heapBgls;
  wgpu::BindGroupLayout* bgls = n <= 4 ? stackBgls : (heapBgls.resize(n), heapBgls.data());
  for (unsigned i = 0; i < n; i++) { Obj* b = P(c, at(c, ls, i)); if (b) bgls[i] = handleOf<wgpu::BindGroupLayout>(b); }
  wgpu::PipelineLayoutDescriptor desc{};
  desc.bindGroupLayoutCount = n; desc.bindGroupLayouts = bgls;
  return wrapHandle(c, K::PipelineLayout, SELF_AS(DeviceObj)->device.CreatePipelineLayout(&desc));
}
FN(deviceCreateBindGroup) {
  JSValueRef d = ARG(0);
  if (!d || !JSValueIsObject(c, d)) return U(c);
  JSObjectRef dObj = (JSObjectRef)d;
  JSValueRef es = getObj(c, dObj, KSTR("entries"));
  const unsigned entryCount = len(c, es);
  wgpu::BindGroupEntry stackEntries[8];
  std::vector<wgpu::BindGroupEntry> heapEntries;
  wgpu::BindGroupEntry* entries = entryCount <= 8 ? stackEntries : (heapEntries.resize(entryCount), heapEntries.data());
  for (unsigned i = 0; i < entryCount; i++) {
    JSValueRef e = at(c, es, i);
    if (!e || !JSValueIsObject(c, e)) continue;
    JSObjectRef eObj = (JSObjectRef)e;
    JSValueRef r = getObj(c, eObj, KSTR("resource"));
    auto& x = entries[i];
    x.binding = (uint32_t)num(c, getObj(c, eObj, KSTR("binding")));
    Obj* ro = P(c, r);
    if (ro && ro->kind == K::Sampler) x.sampler = handleOf<wgpu::Sampler>(ro);
    else if (ro && (ro->kind == K::TextureView || ro->kind == K::Texture)) x.textureView = textureViewOf(ro);
    else if (ro && ro->kind == K::Buffer) { x.buffer = static_cast<BufferObj*>(ro)->buffer; x.size = wgpu::kWholeSize; }
    else if (r && JSValueIsObject(c, r)) {
      JSObjectRef rObj = (JSObjectRef)r;
      x.buffer = asObj<BufferObj>(c, getObj(c, rObj, KSTR("buffer")))->buffer;
      x.offset = (uint64_t)num(c, getObj(c, rObj, KSTR("offset")));
      JSValueRef sz = getObj(c, rObj, KSTR("size"));
      x.size = undef(c, sz) ? wgpu::kWholeSize : (uint64_t)JSValueToNumber(c, sz, nullptr);
    }
  }
  wgpu::BindGroupDescriptor desc{};
  desc.layout = handleVal<wgpu::BindGroupLayout>(c, getObj(c, dObj, KSTR("layout")));
  desc.entryCount = entryCount; desc.entries = entries;
  return wrapHandle(c, K::BindGroup, SELF_AS(DeviceObj)->device.CreateBindGroup(&desc));
}
FN(deviceCreateShaderModule) {
  JSValueRef d = ARG(0);
  std::string code = (d && JSValueIsObject(c, d)) ? str(c, getObj(c, (JSObjectRef)d, KSTR("code"))) : std::string();
  wgpu::ShaderSourceWGSL wgsl{};
  wgsl.code = sv(code);
  wgpu::ShaderModuleDescriptor desc{};
  desc.nextInChain = &wgsl;
  return wrapHandle(c, K::ShaderModule, SELF_AS(DeviceObj)->device.CreateShaderModule(&desc));
}

// pipeline descriptors keep their strings and arrays alive in an arena for the call
struct Arena { std::deque<std::string> strs; std::deque<std::vector<wgpu::ConstantEntry>> consts; std::deque<std::vector<wgpu::VertexAttribute>> attrs;
  std::vector<wgpu::VertexBufferLayout> buffers; std::vector<wgpu::ColorTargetState> targets; std::deque<wgpu::BlendState> blends;
  wgpu::DepthStencilState ds{}; wgpu::FragmentState fs{}; };

void stage(JSContextRef c, JSValueRef v, Arena& A, wgpu::ShaderModule& module, wgpu::StringView& entry, size_t& constCount, const wgpu::ConstantEntry*& consts) {
  if (isNullish(v) || !JSValueIsObject(c, v)) return;
  JSObjectRef vo = (JSObjectRef)v;
  module = handleVal<wgpu::ShaderModule>(c, getObj(c, vo, KSTR("module")));
  JSValueRef ep = getObj(c, vo, KSTR("entryPoint"));
  if (!undef(c, ep)) { A.strs.push_back(str(c, ep)); entry = sv(A.strs.back()); }
  JSValueRef cs = getObj(c, vo, KSTR("constants"));
  if (!undef(c, cs)) {
    JSPropertyNameArrayRef names = JSObjectCopyPropertyNames(c, (JSObjectRef)cs);
    size_t n = JSPropertyNameArrayGetCount(names);
    A.consts.emplace_back(n);
    for (size_t i = 0; i < n; i++) {
      JSStringRef k = JSPropertyNameArrayGetNameAtIndex(names, i);
      size_t m = JSStringGetMaximumUTF8CStringSize(k); std::string key(m, '\0'); key.resize(JSStringGetUTF8CString(k, key.data(), m) - 1);
      A.strs.push_back(key);
      A.consts.back()[i].key = sv(A.strs.back());
      A.consts.back()[i].value = JSValueToNumber(c, JSObjectGetProperty(c, (JSObjectRef)cs, k, nullptr), nullptr);
    }
    JSPropertyNameArrayRelease(names);
    constCount = n; consts = A.consts.back().data();
  }
}

wgpu::RenderPipelineDescriptor renderPipelineDesc(JSContextRef c, JSValueRef d, Arena& A) {
  wgpu::RenderPipelineDescriptor desc{};
  if (isNullish(d) || !JSValueIsObject(c, d)) return desc;
  JSObjectRef dObj = (JSObjectRef)d;
  JSValueRef layout = getObj(c, dObj, KSTR("layout"));
  if (!isNullish(layout) && JSValueIsObject(c, layout)) desc.layout = handleVal<wgpu::PipelineLayout>(c, layout);
  JSValueRef vx = getObj(c, dObj, KSTR("vertex"));
  stage(c, vx, A, desc.vertex.module, desc.vertex.entryPoint, desc.vertex.constantCount, desc.vertex.constants);
  if (!isNullish(vx) && JSValueIsObject(c, vx)) {
    JSValueRef vbs = getObj(c, (JSObjectRef)vx, KSTR("buffers"));
    A.buffers.resize(len(c, vbs));
    for (unsigned i = 0; i < A.buffers.size(); i++) {
      JSValueRef b = at(c, vbs, i);
      auto& vb = A.buffers[i];
      if (isNullish(b) || !JSValueIsObject(c, b)) { vb.stepMode = wgpu::VertexStepMode::Undefined; continue; }
      JSObjectRef bo = (JSObjectRef)b;
      vb.arrayStride = (uint64_t)num(c, getObj(c, bo, KSTR("arrayStride")));
      vb.stepMode = fastStepMode(c, getObj(c, bo, KSTR("stepMode")), wgpu::VertexStepMode::Vertex);
      JSValueRef as = getObj(c, bo, KSTR("attributes"));
      A.attrs.emplace_back(len(c, as));
      for (unsigned j = 0; j < A.attrs.back().size(); j++) {
        JSValueRef a = at(c, as, j);
        if (isNullish(a) || !JSValueIsObject(c, a)) continue;
        JSObjectRef ao = (JSObjectRef)a;
        auto& at_ = A.attrs.back()[j];
        at_.format = fastVertexFormat(c, getObj(c, ao, KSTR("format")), VF::Float32);
        at_.offset = (uint64_t)num(c, getObj(c, ao, KSTR("offset")));
        at_.shaderLocation = (uint32_t)num(c, getObj(c, ao, KSTR("shaderLocation")));
      }
      vb.attributeCount = A.attrs.back().size(); vb.attributes = A.attrs.back().data();
    }
    desc.vertex.bufferCount = A.buffers.size(); desc.vertex.buffers = A.buffers.data();
  }
  JSValueRef pr = getObj(c, dObj, KSTR("primitive"));
  if (!isNullish(pr) && JSValueIsObject(c, pr)) {
    JSObjectRef po = (JSObjectRef)pr;
    desc.primitive.topology = fastTopology(c, getObj(c, po, KSTR("topology")), wgpu::PrimitiveTopology::TriangleList);
    desc.primitive.stripIndexFormat = fastIndexFormat(c, getObj(c, po, KSTR("stripIndexFormat")), wgpu::IndexFormat::Undefined);
    desc.primitive.frontFace = fastFrontFace(c, getObj(c, po, KSTR("frontFace")), wgpu::FrontFace::CCW);
    desc.primitive.cullMode = fastCullMode(c, getObj(c, po, KSTR("cullMode")), wgpu::CullMode::None);
    desc.primitive.unclippedDepth = boolean(c, getObj(c, po, KSTR("unclippedDepth")));
  }
  JSValueRef ds = getObj(c, dObj, KSTR("depthStencil"));
  if (!isNullish(ds) && JSValueIsObject(c, ds)) {
    JSObjectRef dso = (JSObjectRef)ds;
    auto& s = A.ds;
    s.format = fastFormat(c, getObj(c, dso, KSTR("format")), TF::Depth24PlusStencil8);
    JSValueRef dwe = getObj(c, dso, KSTR("depthWriteEnabled"));
    s.depthWriteEnabled = undef(c, dwe) ? wgpu::OptionalBool::Undefined : (JSValueToBoolean(c, dwe) ? wgpu::OptionalBool::True : wgpu::OptionalBool::False);
    s.depthCompare = fastCompare(c, getObj(c, dso, KSTR("depthCompare")), wgpu::CompareFunction::Undefined);
    auto face = [&](JSValueRef f, wgpu::StencilFaceState& out) {
      if (isNullish(f) || !JSValueIsObject(c, f)) {
        out.compare = wgpu::CompareFunction::Always;
        out.failOp = wgpu::StencilOperation::Keep;
        out.depthFailOp = wgpu::StencilOperation::Keep;
        out.passOp = wgpu::StencilOperation::Keep;
        return;
      }
      JSObjectRef fo = (JSObjectRef)f;
      out.compare = fastCompare(c, getObj(c, fo, KSTR("compare")), wgpu::CompareFunction::Always);
      out.failOp = fastStencil(c, getObj(c, fo, KSTR("failOp")), wgpu::StencilOperation::Keep);
      out.depthFailOp = fastStencil(c, getObj(c, fo, KSTR("depthFailOp")), wgpu::StencilOperation::Keep);
      out.passOp = fastStencil(c, getObj(c, fo, KSTR("passOp")), wgpu::StencilOperation::Keep);
    };
    face(getObj(c, dso, KSTR("stencilFront")), s.stencilFront); face(getObj(c, dso, KSTR("stencilBack")), s.stencilBack);
    s.stencilReadMask = (uint32_t)num(c, getObj(c, dso, KSTR("stencilReadMask")), 0xFFFFFFFF);
    s.stencilWriteMask = (uint32_t)num(c, getObj(c, dso, KSTR("stencilWriteMask")), 0xFFFFFFFF);
    s.depthBias = (int32_t)num(c, getObj(c, dso, KSTR("depthBias")));
    s.depthBiasSlopeScale = (float)num(c, getObj(c, dso, KSTR("depthBiasSlopeScale")));
    s.depthBiasClamp = (float)num(c, getObj(c, dso, KSTR("depthBiasClamp")));
    desc.depthStencil = &A.ds;
  }
  JSValueRef ms = getObj(c, dObj, KSTR("multisample"));
  if (!isNullish(ms) && JSValueIsObject(c, ms)) {
    JSObjectRef mso = (JSObjectRef)ms;
    desc.multisample.count = (uint32_t)num(c, getObj(c, mso, KSTR("count")), 1);
    desc.multisample.mask = (uint32_t)num(c, getObj(c, mso, KSTR("mask")), 0xFFFFFFFF);
    desc.multisample.alphaToCoverageEnabled = boolean(c, getObj(c, mso, KSTR("alphaToCoverageEnabled")));
  }
  JSValueRef fr = getObj(c, dObj, KSTR("fragment"));
  if (!isNullish(fr) && JSValueIsObject(c, fr)) {
    JSObjectRef fro = (JSObjectRef)fr;
    stage(c, fr, A, A.fs.module, A.fs.entryPoint, A.fs.constantCount, A.fs.constants);
    JSValueRef ts = getObj(c, fro, KSTR("targets"));
    A.targets.resize(len(c, ts));
    for (unsigned i = 0; i < A.targets.size(); i++) {
      JSValueRef t = at(c, ts, i);
      auto& ct = A.targets[i];
      if (isNullish(t) || !JSValueIsObject(c, t)) { ct.format = TF::Undefined; continue; }
      JSObjectRef to = (JSObjectRef)t;
      ct.format = fastFormat(c, getObj(c, to, KSTR("format")), TF::BGRA8Unorm);
      ct.writeMask = (wgpu::ColorWriteMask)(uint64_t)num(c, getObj(c, to, KSTR("writeMask")), 0xF);
      JSValueRef bl = getObj(c, to, KSTR("blend"));
      if (!isNullish(bl) && JSValueIsObject(c, bl)) {
        JSObjectRef blo = (JSObjectRef)bl;
        A.blends.emplace_back();
        auto comp = [&](JSValueRef v, wgpu::BlendComponent& out) {
          if (isNullish(v) || !JSValueIsObject(c, v)) {
            out.operation = wgpu::BlendOperation::Add;
            out.srcFactor = wgpu::BlendFactor::One;
            out.dstFactor = wgpu::BlendFactor::Zero;
            return;
          }
          JSObjectRef vo = (JSObjectRef)v;
          out.operation = fastBlendOp(c, getObj(c, vo, KSTR("operation")), wgpu::BlendOperation::Add);
          out.srcFactor = fastBlendFactor(c, getObj(c, vo, KSTR("srcFactor")), wgpu::BlendFactor::One);
          out.dstFactor = fastBlendFactor(c, getObj(c, vo, KSTR("dstFactor")), wgpu::BlendFactor::Zero);
        };
        comp(getObj(c, blo, KSTR("color")), A.blends.back().color); comp(getObj(c, blo, KSTR("alpha")), A.blends.back().alpha);
        ct.blend = &A.blends.back();
      }
    }
    A.fs.targetCount = A.targets.size(); A.fs.targets = A.targets.data();
    desc.fragment = &A.fs;
  }
  return desc;
}
FN(deviceCreateRenderPipeline) {
  Arena A; auto desc = renderPipelineDesc(c, ARG(0), A);
  return wrapHandle(c, K::RenderPipeline, SELF_AS(DeviceObj)->device.CreateRenderPipeline(&desc));
}
// dawn compiles on its worker threads and completes spontaneously; the promise settles in a task on the realm, and a
// failure rejects with the GPUPipelineError reason a browser gives
template <typename Pipeline> auto pipelineSettled(DeviceObj* device, Deferred* d) {
  auto* pending = device->borrowed || device->destroyed ? nullptr : &device->pendingPipelines;
  if (pending) ++*pending;
  return [d, pending, post = gPost](wgpu::CreatePipelineAsyncStatus s, Pipeline pipeline, wgpu::StringView m) {
    post([d, s, pipeline, msg = std::string(m.data, m.length)] {
      if (s != wgpu::CreatePipelineAsyncStatus::Success) {
        JSValueRef e = errorValue(msg);
        set(G, (JSObjectRef)e, "reason", jstr(G, s == wgpu::CreatePipelineAsyncStatus::ValidationError ? "validation" : "internal"));
        settle(d, false, e); return;
      }
      if constexpr (std::is_same_v<Pipeline, wgpu::RenderPipeline>) settle(d, true, wrapHandle(G, K::RenderPipeline, pipeline));
      else settle(d, true, wrapHandle(G, K::ComputePipeline, pipeline));
    });
    if (pending && --*pending == 0) pending->notify_one();
  };
}
FN(deviceCreateRenderPipelineAsync) {
  Arena A; auto desc = renderPipelineDesc(c, ARG(0), A);
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  auto* dev = SELF_AS(DeviceObj);
  dev->device.CreateRenderPipelineAsync(&desc, wgpu::CallbackMode::AllowSpontaneous, pipelineSettled<wgpu::RenderPipeline>(dev, d));
  return p;
}
wgpu::ComputePipelineDescriptor computePipelineDesc(JSContextRef c, JSValueRef d, Arena& A) {
  wgpu::ComputePipelineDescriptor desc{};
  JSValueRef layout = get(c, d, "layout");
  if (JSValueIsObject(c, layout)) desc.layout = handleVal<wgpu::PipelineLayout>(c, layout);
  stage(c, get(c, d, "compute"), A, desc.compute.module, desc.compute.entryPoint, desc.compute.constantCount, desc.compute.constants);
  return desc;
}
FN(deviceCreateComputePipeline) {
  Arena A; auto desc = computePipelineDesc(c, ARG(0), A);
  return wrapHandle(c, K::ComputePipeline, SELF_AS(DeviceObj)->device.CreateComputePipeline(&desc));
}
FN(deviceCreateComputePipelineAsync) {
  Arena A; auto desc = computePipelineDesc(c, ARG(0), A);
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  auto* dev = SELF_AS(DeviceObj);
  dev->device.CreateComputePipelineAsync(&desc, wgpu::CallbackMode::AllowSpontaneous, pipelineSettled<wgpu::ComputePipeline>(dev, d));
  return p;
}
FN(deviceCreateCommandEncoder) {
  wgpu::CommandEncoder enc = SELF_AS(DeviceObj)->device.CreateCommandEncoder();
  WGPUCommandEncoder raw = enc.Get();
  JSObjectRef obj = wrapHandle(c, K::CommandEncoder, std::move(enc));
  setActiveSlot(G, gActiveEnc, obj, raw);
  return obj;
}
FN(deviceCreateRenderBundleEncoder) {
  JSValueRef d = ARG(0), formats = get(c, d, "colorFormats");
  std::vector<wgpu::TextureFormat> colors(len(c, formats));
  for (unsigned i = 0; i < colors.size(); i++)
    colors[i] = kFormat(c, at(c, formats, i), TF::Undefined);
  wgpu::RenderBundleEncoderDescriptor desc{};
  const std::string label = str(c, get(c, d, "label"));
  desc.label = sv(label);
  desc.colorFormatCount = colors.size(); desc.colorFormats = colors.data();
  desc.depthStencilFormat = kFormat(c, get(c, d, "depthStencilFormat"), TF::Undefined);
  desc.sampleCount = (uint32_t)num(c, get(c, d, "sampleCount"), 1);
  desc.depthReadOnly = boolean(c, get(c, d, "depthReadOnly"));
  desc.stencilReadOnly = boolean(c, get(c, d, "stencilReadOnly"));
  return wrapHandle(c, K::RenderBundleEncoder, SELF_AS(DeviceObj)->device.CreateRenderBundleEncoder(&desc));
}
FN(deviceCreateQuerySet) {
  wgpu::QuerySetDescriptor desc{};
  desc.type = kQuery(c, get(c, ARG(0), "type"), wgpu::QueryType::Timestamp);
  desc.count = (uint32_t)num(c, get(c, ARG(0), "count"));
  return wrapHandle(c, K::QuerySet, SELF_AS(DeviceObj)->device.CreateQuerySet(&desc));
}
FN(pipelineGetBindGroupLayout) {
  uint32_t i = (uint32_t)num(c, ARG(0));
  wgpu::BindGroupLayout bgl = SELF->kind == K::RenderPipeline
      ? SELF_H(wgpu::RenderPipeline).GetBindGroupLayout(i)
      : SELF_H(wgpu::ComputePipeline).GetBindGroupLayout(i);
  return wrapHandle(c, K::BindGroupLayout, bgl);
}

// ---------- queue ----------
FN(queueSubmit) {
  JSValueRef arr = ARG(0);
  unsigned n = len(c, arr);
  wgpu::CommandBuffer cbs[64];
  for (unsigned i = 0; i < n && i < 64; i++) cbs[i] = handleVal<wgpu::CommandBuffer>(c, at(c, arr, i));
  SELF_AS(QueueObj)->queue.Submit(n, cbs);
  return U(c);
}
FN(queueWriteBuffer) {
  size_t bytes, elem;
  uint8_t* data = bytesOf(c, ARG(2), &bytes, &elem);
  uint64_t off = (uint64_t)num(c, ARG(3)) * elem;
  uint64_t size = undef(c, ARG(4)) ? bytes - off : (uint64_t)num(c, ARG(4)) * elem;
  SELF_AS(QueueObj)->queue.WriteBuffer(asObj<BufferObj>(c, ARG(0))->buffer, (uint64_t)num(c, ARG(1)), data + off, size);
  return U(c);
}
FN(queueWriteTexture) {
  size_t bytes, elem;
  uint8_t* data = bytesOf(c, ARG(1), &bytes, &elem);
  wgpu::TexelCopyTextureInfo dst = texCopy(c, ARG(0));
  wgpu::TexelCopyBufferLayout layout = bufLayout(c, ARG(2));
  wgpu::Extent3D size = extent(c, ARG(3));
  SELF_AS(QueueObj)->queue.WriteTexture(&dst, data, bytes, &layout, &size);
  return U(c);
}
#ifdef __APPLE__
// ---------- canvas frames shared through IOSurface ----------
// an offscreen webgpu canvas draws into an IOSurface, so transferToImageBitmap hands its frame to another
// realm of this process by reference, as a browser's gpu-backed bitmap does, and a reader copies it on the
// gpu. the frame's writes finish at the fences its producer's access ended with; every reader waits on them
using SurfaceFences = std::vector<std::pair<id<MTLSharedEvent>, uint64_t>>;
struct SurfaceFrame {
  IOSurfaceRef surface;
  SurfaceFences fences;
  // an opaque canvas's alpha channel is not part of its picture
  bool opaque;
  // a frame keeps its surface in use, so the producer's pool never draws over a frame someone holds
  SurfaceFrame(IOSurfaceRef s, SurfaceFences f, bool o) : surface((IOSurfaceRef)CFRetain(s)), fences(std::move(f)), opaque(o) { IOSurfaceIncrementUseCount(surface); }
  ~SurfaceFrame() { IOSurfaceDecrementUseCount(surface); CFRelease(surface); }
  SurfaceFrame(const SurfaceFrame&) = delete;
  SurfaceFrame& operator=(const SurfaceFrame&) = delete;
};
using FrameRef = std::shared_ptr<SurfaceFrame>;

struct SurfaceAccess { wgpu::SharedTextureMemory memory; wgpu::Texture texture; void (^completed)(void); };
thread_local std::vector<SurfaceAccess> gSurfaceAccesses;
void endSurfaceAccess(const SurfaceAccess& access);

// the fences dawn exported when an access ended, as shared events another device can wait on
bool exportFences(const wgpu::SharedTextureMemoryEndAccessState& state, SurfaceFences* out) {
  for (size_t i = 0; i < state.fenceCount; i++) {
    wgpu::SharedFenceMTLSharedEventExportInfo event{};
    wgpu::SharedFenceExportInfo info{};
    info.nextInChain = &event;
    state.fences[i].ExportInfo(&info);
    if (info.type != wgpu::SharedFenceType::MTLSharedEvent || !event.sharedEvent) return false;
    out->emplace_back((__bridge id<MTLSharedEvent>)event.sharedEvent, state.signaledValues[i]);
  }
  return true;
}

// a reader's view of an IOSurface on this device, valid for the rest of the task (endSurfaceAccesses).
// completed runs once the gpu has finished every read, or at once when the import fails
wgpu::Texture importSurface(const wgpu::Device& device, IOSurfaceRef surface, const SurfaceFences& fences, void (^completed)(void), std::string* error) {
  for (wgpu::FeatureName f : kSurfaceFeatures)
    if (!device.HasFeature(f)) { completed(); *error = "this GPUDevice's adapter cannot share IOSurface textures"; return nullptr; }
  wgpu::SharedTextureMemoryIOSurfaceDescriptor io{};
  io.ioSurface = surface;
  wgpu::SharedTextureMemoryDescriptor md{};
  md.nextInChain = &io;
  wgpu::SharedTextureMemory memory = device.ImportSharedTextureMemory(&md);
  wgpu::SharedTextureMemoryProperties props{};
  memory.GetProperties(&props);
  // a reader samples or copies the frame and never writes the producer's surface
  wgpu::TextureDescriptor td{};
  td.size = props.size; td.format = props.format;
  td.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc;
  wgpu::Texture texture = memory.CreateTexture(&td);
  std::vector<wgpu::SharedFence> waits;
  std::vector<uint64_t> values;
  for (auto& [event, value] : fences) {
    wgpu::SharedFenceMTLSharedEventDescriptor shared{};
    shared.sharedEvent = (__bridge void*)event;
    wgpu::SharedFenceDescriptor fd{};
    fd.nextInChain = &shared;
    waits.push_back(device.ImportSharedFence(&fd));
    values.push_back(value);
  }
  wgpu::SharedTextureMemoryBeginAccessDescriptor begin{};
  begin.initialized = true;
  begin.fenceCount = waits.size(); begin.fences = waits.data();
  begin.signaledValueCount = values.size(); begin.signaledValues = values.data();
  if (memory.BeginAccess(texture, &begin) != wgpu::Status::Success) {
    texture.Destroy();
    completed();
    *error = "the IOSurface could not be imported into this GPUDevice";
    return nullptr;
  }
  gSurfaceAccesses.push_back({memory, texture, completed});
  return texture;
}

// a canvas's current drawing buffer: the producer's access lasts until the frame is transferred or dropped
struct DrawingBuffer {
  wgpu::SharedTextureMemory memory;
  wgpu::Texture texture;
  IOSurfaceRef surface;
  bool ended = false;
  DrawingBuffer(wgpu::SharedTextureMemory m, wgpu::Texture t, IOSurfaceRef s) : memory(m), texture(t), surface((IOSurfaceRef)CFRetain(s)) { IOSurfaceIncrementUseCount(surface); }
  ~DrawingBuffer() { end(nullptr); CFRelease(surface); }
  // ends the producer's access; fences receives what a reader waits on, or stays empty on failure
  bool end(SurfaceFences* fences) {
    if (ended) return false;
    ended = true;
    wgpu::SharedTextureMemoryEndAccessState state{};
    bool ok = memory.EndAccess(texture, &state) == wgpu::Status::Success && (!fences || exportFences(state, fences));
    texture.Destroy();
    IOSurfaceDecrementUseCount(surface);
    return ok;
  }
};

// one canvas context's IOSurfaces on one device, reused once nobody holds their frames: a canvas
// presents through a few buffers, as a CAMetalLayer does through its drawables
struct SurfacePool {
  struct Entry { IOSurfaceRef surface; wgpu::SharedTextureMemory memory; };
  wgpu::Device device;
  uint32_t width = 0, height = 0;
  TF format = TF::Undefined;
  std::vector<Entry> entries;
  ~SurfacePool() { clear(); }
  void clear() { for (Entry& e : entries) CFRelease(e.surface); entries.clear(); }
};
constexpr size_t kPoolKeep = 4;

JSClassRef surfaceClass(const char* name, void (*finalize)(JSObjectRef)) {
  JSClassDefinition d = kJSClassDefinitionEmpty;
  d.className = name; d.finalize = finalize;
  return JSClassCreate(&d);
}
JSClassRef frameClass() {
  static JSClassRef k = surfaceClass("PeachSurfaceFrame", [](JSObjectRef o) { delete (FrameRef*)JSObjectGetPrivate(o); });
  return k;
}
JSClassRef poolClass() {
  static JSClassRef k = surfaceClass("PeachSurfacePool", [](JSObjectRef o) { delete (SurfacePool*)JSObjectGetPrivate(o); });
  return k;
}
FrameRef frameOf(JSContextRef c, JSValueRef v) {
  if (undef(c, v) || !JSValueIsObjectOfClass(c, v, frameClass())) return nullptr;
  return *(FrameRef*)JSObjectGetPrivate((JSObjectRef)v);
}

// frames between realms: a message carries a token the receiving realm adopts. a token nobody adopts
// (its message was dropped with a closed port) expires, so its surface returns to the producer's pool
std::mutex gSharesLock;
std::unordered_map<uint64_t, std::pair<FrameRef, double>> gShares;
uint64_t gNextShare = 1;
constexpr double kShareExpirySeconds = 10;

FN(nCanvasSurfacePool) { return JSObjectMake(c, poolClass(), new SurfacePool()); }
// canvasSurfaceTexture(device, width, height, format, usage, pool): the canvas's next drawing buffer
FN(nCanvasSurfaceTexture) {
  Obj* devBase = P(c, ARG(0));
  uint32_t width = (uint32_t)num(c, ARG(1)), height = (uint32_t)num(c, ARG(2));
  TF format = kFormat(c, ARG(3), TF::Undefined);
  wgpu::TextureUsage usage = (wgpu::TextureUsage)(uint64_t)num(c, ARG(4));
  if (!JSValueIsObjectOfClass(c, ARG(5), poolClass())) return throwErr(c, exc, "canvasSurfaceTexture: no surface pool");
  SurfacePool* pool = (SurfacePool*)JSObjectGetPrivate((JSObjectRef)ARG(5));
  if (!devBase || devBase->kind != K::Device) return throwErr(c, exc, "canvasSurfaceTexture: no device");
  auto* dev = static_cast<DeviceObj*>(devBase);
  // the formats a webgpu canvas configures, as the IOSurface formats dawn imports them from
  OSType pixelFormat = format == TF::BGRA8Unorm ? kCVPixelFormatType_32BGRA
    : format == TF::RGBA8Unorm ? kCVPixelFormatType_32RGBA
    : format == TF::RGBA16Float ? kCVPixelFormatType_64RGBAHalf : 0;
  if (!pixelFormat) return throwErr(c, exc, "canvasSurfaceTexture: a canvas is bgra8unorm, rgba8unorm or rgba16float");
  if (pool->device.Get() != dev->device.Get() || pool->width != width || pool->height != height || pool->format != format) {
    pool->clear();
    pool->device = dev->device; pool->width = width; pool->height = height; pool->format = format;
  }
  SurfacePool::Entry* entry = nullptr;
  for (SurfacePool::Entry& e : pool->entries) if (!IOSurfaceIsInUse(e.surface)) { entry = &e; break; }
  if (!entry) {
    IOSurfaceRef surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{
      (id)kIOSurfaceWidth: @(width), (id)kIOSurfaceHeight: @(height),
      (id)kIOSurfaceBytesPerElement: @(format == TF::RGBA16Float ? 8 : 4), (id)kIOSurfacePixelFormat: @(pixelFormat)});
    if (!surface) return throwErr(c, exc, "canvasSurfaceTexture: the IOSurface could not be allocated");
    wgpu::SharedTextureMemoryIOSurfaceDescriptor io{};
    io.ioSurface = surface;
    wgpu::SharedTextureMemoryDescriptor md{};
    md.nextInChain = &io;
    pool->entries.push_back({surface, dev->device.ImportSharedTextureMemory(&md)});
    entry = &pool->entries.back();
  }
  wgpu::TextureDescriptor td{};
  td.size = {width, height, 1}; td.format = format; td.usage = usage;
  wgpu::Texture texture = entry->memory.CreateTexture(&td);
  // a canvas's drawing buffer starts transparent: dawn clears an uninitialized access before first use
  wgpu::SharedTextureMemoryBeginAccessDescriptor begin{};
  begin.initialized = false;
  if (entry->memory.BeginAccess(texture, &begin) != wgpu::Status::Success) {
    texture.Destroy();
    return throwErr(c, exc, "canvasSurfaceTexture: the canvas surface could not be drawn into");
  }
  auto* o = new TextureObj();
  o->texture = texture;
  o->drawing = std::make_shared<DrawingBuffer>(entry->memory, texture, entry->surface);
  o->width = width; o->height = height; o->format = format; o->usage = (uint64_t)usage;
  // surfaces beyond what a canvas presents through go once their frames are released
  if (pool->entries.size() > kPoolKeep)
    std::erase_if(pool->entries, [&](SurfacePool::Entry& e) {
      bool drop = &e != entry && !IOSurfaceIsInUse(e.surface) && pool->entries.size() > kPoolKeep;
      if (drop) CFRelease(e.surface);
      return drop;
    });
  return wrap(c, o);
}
// canvasSurfaceFrame(texture, opaque): ends the drawing buffer's access and returns its frame
FN(nCanvasSurfaceFrame) {
  Obj* tb = P(c, ARG(0));
  auto* t = tb && tb->kind == K::Texture ? static_cast<TextureObj*>(tb) : nullptr;
  if (!t || !t->drawing) return throwErr(c, exc, "canvasSurfaceFrame: not a canvas surface texture");
  std::shared_ptr<DrawingBuffer> drawing = std::move(t->drawing);
  SurfaceFences fences;
  if (!drawing->end(&fences)) return throwErr(c, exc, "canvasSurfaceFrame: the canvas frame could not be handed on");
  return JSObjectMake(c, frameClass(), new FrameRef(std::make_shared<SurfaceFrame>(drawing->surface, std::move(fences), boolean(c, ARG(1)))));
}
FN(nSurfaceShare) {
  FrameRef frame = frameOf(c, ARG(0));
  if (!frame) return throwErr(c, exc, "surfaceShare: the bitmap was closed");
  double now = CACurrentMediaTime();
  std::lock_guard<std::mutex> guard(gSharesLock);
  std::erase_if(gShares, [&](auto& share) { return now - share.second.second > kShareExpirySeconds; });
  uint64_t token = gNextShare++;
  gShares[token] = {std::move(frame), now};
  return JSValueMakeNumber(c, (double)token);
}
FN(nSurfaceAdopt) {
  uint64_t token = (uint64_t)num(c, ARG(0));
  FrameRef frame;
  {
    std::lock_guard<std::mutex> guard(gSharesLock);
    auto found = gShares.find(token);
    if (found != gShares.end()) { frame = std::move(found->second.first); gShares.erase(found); }
  }
  if (!frame) return throwErr(c, exc, "surfaceAdopt: the canvas frame expired before it arrived");
  return JSObjectMake(c, frameClass(), new FrameRef(std::move(frame)));
}
FN(nSurfaceRelease) {
  if (JSValueIsObjectOfClass(c, ARG(0), frameClass())) ((FrameRef*)JSObjectGetPrivate((JSObjectRef)ARG(0)))->reset();
  return U(c);
}
// surfacePixels(frame): the frame's premultiplied rgba rows, for a reader that needs them on the cpu
FN(nSurfacePixels) {
  FrameRef frame = frameOf(c, ARG(0));
  if (!frame) return throwErr(c, exc, "surfacePixels: the bitmap was closed");
  for (auto& [event, value] : frame->fences)
    if (![event waitUntilSignaledValue:value timeoutMS:UINT64_MAX]) return throwErr(c, exc, "surfacePixels: the frame's gpu work never finished");
  IOSurfaceRef surface = frame->surface;
  OSType pixelFormat = IOSurfaceGetPixelFormat(surface);
  if (pixelFormat != kCVPixelFormatType_32BGRA && pixelFormat != kCVPixelFormatType_32RGBA)
    return throwErr(c, exc, "surfacePixels: the rows of an rgba16float canvas are not available in the native host yet");
  IOSurfaceLock(surface, kIOSurfaceLockReadOnly, nullptr);
  size_t width = IOSurfaceGetWidth(surface), height = IOSurfaceGetHeight(surface), stride = IOSurfaceGetBytesPerRow(surface);
  bool bgra = pixelFormat == kCVPixelFormatType_32BGRA;
  const uint8_t* rows = (const uint8_t*)IOSurfaceGetBaseAddress(surface);
  uint8_t* pixels = (uint8_t*)malloc(width * height * 4);
  for (size_t y = 0; y < height; y++) {
    const uint8_t* src = rows + y * stride;
    uint8_t* dst = pixels + y * width * 4;
    if (bgra) for (size_t x = 0; x < width * 4; x += 4) { dst[x] = src[x + 2]; dst[x + 1] = src[x + 1]; dst[x + 2] = src[x]; dst[x + 3] = src[x + 3]; }
    else memcpy(dst, src, width * 4);
    if (frame->opaque) for (size_t x = 3; x < width * 4; x += 4) dst[x] = 255;
  }
  IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, nullptr);
  return JSObjectMakeTypedArrayWithBytesNoCopy(c, kJSTypedArrayTypeUint8Array, pixels, width * height * 4,
    [](void* bytes, void*) { free(bytes); }, nullptr, exc);
}

#else

struct NativeBitmap {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<uint8_t> rgba;
  bool opaque = false;
};

JSClassRef nativeBitmapClass() {
  static JSClassRef k = [] {
    JSClassDefinition d = kJSClassDefinitionEmpty;
    d.className = "PeachNativeBitmap";
    d.finalize = [](JSObjectRef o) { delete (NativeBitmap*)JSObjectGetPrivate(o); };
    return JSClassCreate(&d);
  }();
  return k;
}

#endif

static void writeExternalPixels(wgpu::Queue& queue, const uint8_t* data, uint32_t srcW,
    wgpu::Origin3D so, bool flipY, wgpu::AlphaMode alpha, const wgpu::TexelCopyTextureInfo& dst,
    bool premultiplied, wgpu::Extent3D size) {
  auto format = dst.texture.GetFormat();
  bool bgra = format == TF::BGRA8Unorm || format == TF::BGRA8UnormSrgb;
  wgpu::TexelCopyBufferLayout layout{};
  layout.rowsPerImage = size.height;
  if (!flipY && !bgra && alpha == (premultiplied ? wgpu::AlphaMode::Premultiplied : wgpu::AlphaMode::Unpremultiplied)) {
    layout.bytesPerRow = srcW * 4;
    size_t start = (size_t)so.y * srcW + so.x;
    size_t count = (size_t)(size.height - 1) * srcW + size.width;
    queue.WriteTexture(&dst, data + start * 4, count * 4, &layout, &size);
    return;
  }
  std::vector<uint8_t> out((size_t)size.width * size.height * 4);
  for (uint32_t y = 0; y < size.height; y++) {
    uint32_t sy = flipY ? so.y + size.height - 1 - y : so.y + y;
    const uint8_t* row = data + ((size_t)sy * srcW + so.x) * 4;
    uint8_t* o = out.data() + (size_t)y * size.width * 4;
    for (uint32_t x = 0; x < size.width; x++) {
      uint8_t r = row[x * 4], g = row[x * 4 + 1], b = row[x * 4 + 2], a = alpha == wgpu::AlphaMode::Opaque ? 255 : row[x * 4 + 3];
      if (alpha == wgpu::AlphaMode::Unpremultiplied && premultiplied) {
        r = (r * a + 127) / 255;
        g = (g * a + 127) / 255;
        b = (b * a + 127) / 255;
      } else if (alpha == wgpu::AlphaMode::Premultiplied && !premultiplied && a && a != 255) {
        r = (uint8_t)std::min(255, r * 255 / a);
        g = (uint8_t)std::min(255, g * 255 / a);
        b = (uint8_t)std::min(255, b * 255 / a);
      }
      o[x * 4] = bgra ? b : r; o[x * 4 + 1] = g; o[x * 4 + 2] = bgra ? r : b; o[x * 4 + 3] = a;
    }
  }
  layout.bytesPerRow = size.width * 4;
  queue.WriteTexture(&dst, out.data(), out.size(), &layout, &size);
}

// ImageData.data holds straight rgba8. ImageBitmap carries premultiplied rows in __pixels or a native frame.
FN(queueCopyExternalImageToTexture) {
  auto* q = SELF_AS(QueueObj);
  JSValueRef src = ARG(0), dstDesc = ARG(1);
  JSValueRef bitmap = get(c, src, "source");
  JSValueRef surfaceVal = get(c, bitmap, "__surface");
#ifdef __APPLE__
  if (!undef(c, surfaceVal) && JSValueIsObjectOfClass(c, surfaceVal, frameClass())) {
    FrameRef frame = frameOf(c, surfaceVal);
    if (!frame) return throwErr(c, exc, "copyExternalImageToTexture: ImageBitmap is closed");
    std::string error;
    wgpu::Texture texture = importSurface(q->device, frame->surface, frame->fences, ^{ (void)frame; }, &error);
    if (!texture) return throwErr(c, exc, "copyExternalImageToTexture: " + error);
    wgpu::TexelCopyTextureInfo from{};
    from.texture = texture;
    from.origin = origin(c, get(c, src, "origin"));
    wgpu::TexelCopyTextureInfo to = texCopy(c, dstDesc);
    wgpu::Extent3D size = extent(c, ARG(2));
    wgpu::CopyTextureForBrowserOptions options{};
    options.flipY = boolean(c, get(c, src, "flipY"));
    // dawn's CopyTextureForBrowser applies kDecodeForSrgbDstFormat automatically for srgb destinations
    options.srcAlphaMode = frame->opaque ? wgpu::AlphaMode::Opaque : wgpu::AlphaMode::Premultiplied;
    options.dstAlphaMode = boolean(c, get(c, dstDesc, "premultipliedAlpha")) ? wgpu::AlphaMode::Premultiplied : wgpu::AlphaMode::Unpremultiplied;
    // direct hardware texture blit when format, orientation, and alpha mode match — avoids
    // compiling dawn's internal CopyForBrowser shader module on the main thread.
    if (!options.flipY && to.texture && texture.GetFormat() == to.texture.GetFormat() &&
        options.srcAlphaMode == options.dstAlphaMode &&
        (to.texture.GetUsage() & wgpu::TextureUsage::CopyDst)) {
      wgpu::CommandEncoder encoder = q->device.CreateCommandEncoder();
      encoder.CopyTextureToTexture(&from, &to, &size);
      wgpu::CommandBuffer cmd = encoder.Finish();
      q->queue.Submit(1, &cmd);
    } else {
      q->queue.CopyTextureForBrowser(&from, &to, &size, &options);
    }
    // CopyTextureForBrowser submits immediately, so end the temporary access now and let its fence retain frame
    SurfaceAccess access = std::move(gSurfaceAccesses.back());
    gSurfaceAccesses.pop_back();
    endSurfaceAccess(access);
    return U(c);
  }
#endif
  wgpu::Origin3D so = origin(c, get(c, src, "origin"));
  bool flipY = boolean(c, get(c, src, "flipY"));
  wgpu::TexelCopyTextureInfo dst = texCopy(c, dstDesc);
  bool premultiplied = boolean(c, get(c, dstDesc, "premultipliedAlpha"));
  wgpu::Extent3D size = extent(c, ARG(2));
  const uint8_t* data;
  uint32_t srcW, srcH;
  wgpu::AlphaMode alpha;
#ifndef __APPLE__
  if (!undef(c, surfaceVal) && JSValueIsObjectOfClass(c, surfaceVal, nativeBitmapClass())) {
    auto* nb = (NativeBitmap*)JSObjectGetPrivate((JSObjectRef)surfaceVal);
    if (!nb || nb->rgba.empty()) return throwErr(c, exc, "copyExternalImageToTexture: ImageBitmap is closed");
    data = nb->rgba.data();
    srcW = nb->width;
    srcH = nb->height;
    alpha = nb->opaque ? wgpu::AlphaMode::Opaque : wgpu::AlphaMode::Premultiplied;
  } else
#endif
  {
    JSValueRef px = get(c, bitmap, "__pixels");
    alpha = wgpu::AlphaMode::Premultiplied;
    if (undef(c, px)) {
      px = get(c, bitmap, "data");
      if (JSValueGetTypedArrayType(c, px, nullptr) != kJSTypedArrayTypeUint8ClampedArray)
        return throwErr(c, exc, "copyExternalImageToTexture: source has no decoded pixels");
      alpha = wgpu::AlphaMode::Unpremultiplied;
    }
    srcW = (uint32_t)num(c, get(c, bitmap, "width"));
    srcH = (uint32_t)num(c, get(c, bitmap, "height"));
    size_t bytes, elem;
    data = bytesOf(c, px, &bytes, &elem);
    if (!data || bytes % 4 || (uint64_t)srcW * srcH != bytes / 4)
      return throwErr(c, exc, "copyExternalImageToTexture: invalid pixel buffer");
  }
  if (size.depthOrArrayLayers > 1 || (uint64_t)so.x + size.width > srcW || (uint64_t)so.y + size.height > srcH)
    return throwErr(c, exc, "copyExternalImageToTexture: source rectangle is out of bounds");
  if (size.width && size.height && size.depthOrArrayLayers)
    writeExternalPixels(q->queue, data, srcW, so, flipY, alpha, dst, premultiplied, size);
  return U(c);
}
FN(queueOnSubmittedWorkDone) {
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  SELF_AS(QueueObj)->queue.OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous,
      [d, post = gPost](wgpu::QueueWorkDoneStatus status, wgpu::StringView message) {
    post([d, status, error = std::string(message.data ? message.data : "", message.length)] {
      const bool ok = status == wgpu::QueueWorkDoneStatus::Success;
      settle(d, ok, ok ? U(G) : errorValue(error));
    });
  });
  return p;
}

// ---------- buffer ----------
JSObjectRef mapError(const std::string& message, bool aborted = false) {
  auto error = (JSObjectRef)errorValue(message);
  set(G, error, "name", jstr(G, aborted ? "AbortError" : "OperationError"));
  return error;
}
FN(bufferMapAsync) {
  auto* b = SELF_AS(BufferObj);
  Deferred* d; JSObjectRef p = makePromise(c, &d);
  auto mode = (wgpu::MapMode)(uint64_t)num(c, ARG(0));
  uint64_t off = (uint64_t)num(c, ARG(1));
  size_t size = undef(c, ARG(2)) ? (size_t)(b->size - off) : (size_t)num(c, ARG(2));
  if (b->pending || b->buffer.GetMapState() != wgpu::BufferMapState::Unmapped) {
    settle(d, false, mapError("the buffer is already mapped or has a pending map"));
    return p;
  }
  JSValueProtect(c, self);
  d->buffer = self;
  b->pending = d;
  b->writable = mode == wgpu::MapMode::Write;
  b->buffer.MapAsync(mode, off, size, wgpu::CallbackMode::AllowSpontaneous,
    [d, post = gPost](wgpu::MapAsyncStatus s, wgpu::StringView m) {
      post([d, s, msg = std::string(m.data, m.length)] {
        // unmap can race even a successful Dawn callback while its realm task is queued
        auto* b = static_cast<BufferObj*>(JSObjectGetPrivate(d->buffer));
        if (b->pending != d) { settle(d, false, mapError("the buffer mapping was canceled", true)); return; }
        b->pending = nullptr;
        if (s == wgpu::MapAsyncStatus::Success) settle(d, true, U(G));
        else settle(d, false, mapError(msg, s == wgpu::MapAsyncStatus::Aborted));
      });
    });
  return p;
}
template<bool direct> FN(bufferGetMappedRange) {
  auto* b = SELF_AS(BufferObj);
  uint64_t off = (uint64_t)num(c, ARG(0));
  size_t size = undef(c, ARG(1)) ? (size_t)(b->size - off) : (size_t)num(c, ARG(1));
  if (b->pending || off > b->size || size > b->size - off) {
    *exc = mapError("the requested range is not mapped"); return U(c);
  }
  const void* ptr = b->buffer.GetConstMappedRange(off, size);
  if (!ptr) { *exc = mapError("getMappedRange failed"); return U(c); }
  auto& r = gRanges;
  if (!b->views) {
    JSValueRef target = self;
    b->views = std::make_unique<MappedViews>();
    auto& v = *b->views;
    v.weak = JSObjectCallAsConstructor(c, r.weak, 1, &target, nullptr);
    JSValueRef watch[] = {self, v.weak, v.weak};
    JSObjectCallAsFunction(c, r.watch, r.registry, 3, watch, nullptr);
    r.buffers.emplace(v.weak, b->device);
    v.list = JSObjectMakeArray(c, 0, nullptr, nullptr);
    JSValueRef link[] = {self, v.list};
    JSObjectCallAsFunction(c, r.set, r.links, 2, link, nullptr);
  }
  auto& v = *b->views;
  for (const auto& range : v.ranges) {
    if (off < range.offset + range.size && range.offset < off + size) {
      *exc = mapError("getMappedRange overlaps a range already returned");
      return U(c);
    }
  }
  // direct_webgpu copies to and from the wasm heap. only guest-visible buffers can
  // be transferred out of the mapping, so those need their own storage.
  auto* data = (uint8_t*)ptr;
  JSTypedArrayBytesDeallocator freeData = nullptr;
  if constexpr (!direct) {
    data = static_cast<uint8_t*>(malloc(size ? size : 1));
    if (!data) return throwErr(c, exc, "getMappedRange allocation failed");
    if (size) memcpy(data, ptr, size);
    freeData = [](void* p, void*) { free(p); };
  }
  auto bytes = JSObjectMakeArrayBufferWithBytesNoCopy(c, data, size, freeData, nullptr, exc);
  if (!bytes) return U(c);
  JSObjectSetPropertyAtIndex(c, v.list, v.ranges.size(), bytes, nullptr);
  v.ranges.push_back({bytes, off, size, data, !direct && b->writable});
  JSValueRef link[] = {bytes, self};
  JSObjectCallAsFunction(c, r.set, r.links, 2, link, nullptr);
  return bytes;
}
FN(bufferUnmap) {
  auto* b = SELF_AS(BufferObj);
  b->pending = nullptr;
  finishViews(c, self, b, true);
  b->buffer.Unmap();
  return U(c);
}
FN(bufferDestroy) {
  auto* b = SELF_AS(BufferObj);
  b->pending = nullptr;
  finishViews(c, self, b, false);
  b->buffer.Destroy();
  return U(c);
}
JSValueRef bufferSize(JSContextRef c, JSObjectRef self, JSStringRef, JSValueRef*) { return JSValueMakeNumber(c, (double)SELF_AS(BufferObj)->size); }
JSValueRef bufferUsage(JSContextRef c, JSObjectRef self, JSStringRef, JSValueRef*) { return JSValueMakeNumber(c, (double)SELF_AS(BufferObj)->usage); }
JSValueRef bufferMapState(JSContextRef c, JSObjectRef self, JSStringRef, JSValueRef*) {
  auto* b = SELF_AS(BufferObj);
  if (b->pending) return jstr(c, "pending");
  return jstr(c, b->buffer.GetMapState() == wgpu::BufferMapState::Mapped ? "mapped" : "unmapped");
}

// ---------- texture ----------
FN(textureCreateView) {
  JSValueRef d = ARG(0);
  auto* tex = SELF_AS(TextureObj);
  if (isNullish(d) || !JSValueIsObject(c, d)) return wrapHandle(c, K::TextureView, tex->texture.CreateView());
  JSObjectRef o = (JSObjectRef)d;
  wgpu::TextureViewDescriptor desc{};
  desc.format = fastFormat(c, getObj(c, o, KSTR("format")), TF::Undefined);
  desc.dimension = fastViewDim(c, getObj(c, o, KSTR("dimension")), wgpu::TextureViewDimension::Undefined);
  desc.aspect = fastAspect(c, getObj(c, o, KSTR("aspect")), wgpu::TextureAspect::All);
  desc.usage = wgpu::TextureUsage((uint64_t)num(c, getObj(c, o, KSTR("usage"))));
  desc.baseMipLevel = (uint32_t)num(c, getObj(c, o, KSTR("baseMipLevel")));
  desc.mipLevelCount = (uint32_t)num(c, getObj(c, o, KSTR("mipLevelCount")), wgpu::kMipLevelCountUndefined);
  desc.baseArrayLayer = (uint32_t)num(c, getObj(c, o, KSTR("baseArrayLayer")));
  desc.arrayLayerCount = (uint32_t)num(c, getObj(c, o, KSTR("arrayLayerCount")), wgpu::kArrayLayerCountUndefined);
  return wrapHandle(c, K::TextureView, tex->texture.CreateView(&desc));
}
FN(textureDestroy) {
  auto* t = SELF_AS(TextureObj);
  if (t->drawing) t->drawing.reset();
  if (!t->borrowed) t->texture.Destroy();
  return U(c);
}
#define TEXGET(name, expr) JSValueRef name(JSContextRef c, JSObjectRef self, JSStringRef, JSValueRef*) { auto* t = SELF_AS(TextureObj); return expr; }
TEXGET(texWidth, JSValueMakeNumber(c, t->width))
TEXGET(texHeight, JSValueMakeNumber(c, t->height))
TEXGET(texDepth, JSValueMakeNumber(c, t->depth))
TEXGET(texMips, JSValueMakeNumber(c, t->mips))
TEXGET(texSamples, JSValueMakeNumber(c, t->samples))
TEXGET(texUsage, JSValueMakeNumber(c, (double)t->usage))
TEXGET(texFormat, jstr(c, kFormat.name(t->format)))
TEXGET(texDimension, jstr(c, kTexDim.name(t->dim)))

// ---------- command encoder ----------
FN(encoderBeginRenderPass) {
  JSValueRef d = ARG(0);
  if (!d || !JSValueIsObject(c, d)) return U(c);
  JSObjectRef dObj = (JSObjectRef)d;
  JSValueRef cas = getObj(c, dObj, KSTR("colorAttachments"));
  const unsigned colorCount = len(c, cas);
  wgpu::RenderPassColorAttachment stackColors[4];
  std::vector<wgpu::RenderPassColorAttachment> heapColors;
  wgpu::RenderPassColorAttachment* colors = colorCount <= 4 ? stackColors : (heapColors.resize(colorCount), heapColors.data());
  for (unsigned i = 0; i < colorCount; i++) {
    JSValueRef a = at(c, cas, i);
    auto& x = colors[i];
    if (!a || !JSValueIsObject(c, a)) continue;
    JSObjectRef aObj = (JSObjectRef)a;
    x.view = textureViewOf(P(c, getObj(c, aObj, KSTR("view"))));
    x.resolveTarget = textureViewOf(P(c, getObj(c, aObj, KSTR("resolveTarget"))));
    JSValueRef slice = getObj(c, aObj, KSTR("depthSlice"));
    x.depthSlice = undef(c, slice) ? wgpu::kDepthSliceUndefined : (uint32_t)JSValueToNumber(c, slice, nullptr);
    x.loadOp = fastLoadOp(c, getObj(c, aObj, KSTR("loadOp")), wgpu::LoadOp::Load);
    x.storeOp = fastStoreOp(c, getObj(c, aObj, KSTR("storeOp")), wgpu::StoreOp::Store);
    if (x.loadOp == wgpu::LoadOp::Clear) x.clearValue = color(c, getObj(c, aObj, KSTR("clearValue")));
  }
  wgpu::RenderPassDescriptor desc{};
  desc.colorAttachmentCount = colorCount; desc.colorAttachments = colors;
  wgpu::RenderPassDepthStencilAttachment dsa{};
  JSValueRef ds = getObj(c, dObj, KSTR("depthStencilAttachment"));
  if (!isNullish(ds) && JSValueIsObject(c, ds)) {
    JSObjectRef dsObj = (JSObjectRef)ds;
    dsa.view = textureViewOf(P(c, getObj(c, dsObj, KSTR("view"))));
    dsa.depthLoadOp = fastLoadOp(c, getObj(c, dsObj, KSTR("depthLoadOp")), wgpu::LoadOp::Undefined);
    dsa.depthStoreOp = fastStoreOp(c, getObj(c, dsObj, KSTR("depthStoreOp")), wgpu::StoreOp::Undefined);
    dsa.depthClearValue = (float)num(c, getObj(c, dsObj, KSTR("depthClearValue")), NAN);
    dsa.depthReadOnly = boolean(c, getObj(c, dsObj, KSTR("depthReadOnly")));
    dsa.stencilLoadOp = fastLoadOp(c, getObj(c, dsObj, KSTR("stencilLoadOp")), wgpu::LoadOp::Undefined);
    dsa.stencilStoreOp = fastStoreOp(c, getObj(c, dsObj, KSTR("stencilStoreOp")), wgpu::StoreOp::Undefined);
    dsa.stencilClearValue = (uint32_t)num(c, getObj(c, dsObj, KSTR("stencilClearValue")));
    dsa.stencilReadOnly = boolean(c, getObj(c, dsObj, KSTR("stencilReadOnly")));
    desc.depthStencilAttachment = &dsa;
  }
  wgpu::PassTimestampWrites tw{};
  JSValueRef tws = getObj(c, dObj, KSTR("timestampWrites"));
  if (!isNullish(tws) && JSValueIsObject(c, tws)) {
    JSObjectRef twObj = (JSObjectRef)tws;
    tw.querySet = handleVal<wgpu::QuerySet>(c, getObj(c, twObj, KSTR("querySet")));
    tw.beginningOfPassWriteIndex = (uint32_t)num(c, getObj(c, twObj, KSTR("beginningOfPassWriteIndex")), wgpu::kQuerySetIndexUndefined);
    tw.endOfPassWriteIndex = (uint32_t)num(c, getObj(c, twObj, KSTR("endOfPassWriteIndex")), wgpu::kQuerySetIndexUndefined);
    desc.timestampWrites = &tw;
  }
  Obj* oq = P(c, getObj(c, dObj, KSTR("occlusionQuerySet")));
  if (oq) desc.occlusionQuerySet = handleOf<wgpu::QuerySet>(oq);
  wgpu::RenderPassEncoder pass = SELF_H(wgpu::CommandEncoder).BeginRenderPass(&desc);
  WGPURenderPassEncoder raw = pass.Get();
  JSObjectRef obj = wrapHandle(c, K::RenderPassEncoder, std::move(pass));
  setActiveSlot(G, gActivePass, obj, raw);
  return obj;
}
FN(encoderBeginComputePass) {
  return wrapHandle(c, K::ComputePass, SELF_H(wgpu::CommandEncoder).BeginComputePass());
}
FN(encoderCopyBufferToBuffer) {
  SELF_H(wgpu::CommandEncoder).CopyBufferToBuffer(asObj<BufferObj>(c, ARG(0))->buffer, (uint64_t)num(c, ARG(1)), asObj<BufferObj>(c, ARG(2))->buffer, (uint64_t)num(c, ARG(3)), (uint64_t)num(c, ARG(4)));
  return U(c);
}
FN(encoderCopyBufferToTexture) {
  auto src = bufCopy(c, ARG(0)); auto dst = texCopy(c, ARG(1)); auto size = extent(c, ARG(2));
  SELF_H(wgpu::CommandEncoder).CopyBufferToTexture(&src, &dst, &size);
  return U(c);
}
FN(encoderCopyTextureToBuffer) {
  auto src = texCopy(c, ARG(0)); auto dst = bufCopy(c, ARG(1)); auto size = extent(c, ARG(2));
  SELF_H(wgpu::CommandEncoder).CopyTextureToBuffer(&src, &dst, &size);
  return U(c);
}
FN(encoderCopyTextureToTexture) {
  auto src = texCopy(c, ARG(0)); auto dst = texCopy(c, ARG(1)); auto size = extent(c, ARG(2));
  SELF_H(wgpu::CommandEncoder).CopyTextureToTexture(&src, &dst, &size);
  return U(c);
}
FN(encoderClearBuffer) {
  uint64_t off = (uint64_t)num(c, ARG(1));
  SELF_H(wgpu::CommandEncoder).ClearBuffer(asObj<BufferObj>(c, ARG(0))->buffer, off, undef(c, ARG(2)) ? wgpu::kWholeSize : (uint64_t)num(c, ARG(2)));
  return U(c);
}
FN(encoderResolveQuerySet) {
  SELF_H(wgpu::CommandEncoder).ResolveQuerySet(handleVal<wgpu::QuerySet>(c, ARG(0)), (uint32_t)num(c, ARG(1)), (uint32_t)num(c, ARG(2)), asObj<BufferObj>(c, ARG(3))->buffer, (uint64_t)num(c, ARG(4)));
  return U(c);
}
FN(encoderFinish) {
  if (self == gActiveEnc.obj) clearActiveSlot(G, gActiveEnc);
  return wrapHandle(c, K::CommandBuffer, SELF_H(wgpu::CommandEncoder).Finish());
}

// ---------- passes ----------
FN(passSetPipeline) {
  Obj* p = P(c, ARG(0));
  if (SELF->kind == K::RenderPassEncoder) SELF_H(wgpu::RenderPassEncoder).SetPipeline(handleOf<wgpu::RenderPipeline>(p));
  else if (SELF->kind == K::RenderBundleEncoder) SELF_H(wgpu::RenderBundleEncoder).SetPipeline(handleOf<wgpu::RenderPipeline>(p));
  else SELF_H(wgpu::ComputePassEncoder).SetPipeline(handleOf<wgpu::ComputePipeline>(p));
  return U(c);
}
FN(passSetBindGroup) {
  uint32_t idx = (uint32_t)num(c, ARG(0));
  Obj* g = P(c, ARG(1));
  uint32_t offs[16]; size_t n = 0;
  JSValueRef o = ARG(2);
  if (!undef(c, o)) {
    if (JSValueIsArray(c, o)) { n = len(c, o); for (size_t i = 0; i < n && i < 16; i++) offs[i] = (uint32_t)num(c, at(c, o, (unsigned)i)); }
    else {  // Uint32Array + start + length form
      size_t bytes, elem; uint32_t* base = (uint32_t*)bytesOf(c, o, &bytes, &elem);
      size_t start = (size_t)num(c, ARG(3)); n = (size_t)num(c, ARG(4));
      for (size_t i = 0; i < n && i < 16; i++) offs[i] = base[start + i];
    }
  }
  wgpu::BindGroup bg = g ? handleOf<wgpu::BindGroup>(g) : nullptr;
  if (SELF->kind == K::RenderPassEncoder) SELF_H(wgpu::RenderPassEncoder).SetBindGroup(idx, bg, n, offs);
  else if (SELF->kind == K::RenderBundleEncoder) SELF_H(wgpu::RenderBundleEncoder).SetBindGroup(idx, bg, n, offs);
  else SELF_H(wgpu::ComputePassEncoder).SetBindGroup(idx, bg, n, offs);
  return U(c);
}
template <K kind> auto& renderCommands(Obj* o) {
  if constexpr (kind == K::RenderBundleEncoder) return handleOf<wgpu::RenderBundleEncoder>(o);
  else return handleOf<wgpu::RenderPassEncoder>(o);
}
FN(passExecuteBundles) {
  JSValueRef input = ARG(0);
  std::vector<wgpu::RenderBundle> bundles(len(c, input));
  for (unsigned i = 0; i < bundles.size(); i++) {
    JSValueRef bundle = at(c, input, i);
    if (!JSValueIsObjectOfClass(c, bundle, gClasses[(int)K::RenderBundle]))
      return throwErr(c, exc, "executeBundles requires render bundles");
    bundles[i] = handleVal<wgpu::RenderBundle>(c, bundle);
  }
  SELF_H(wgpu::RenderPassEncoder).ExecuteBundles(bundles.size(), bundles.data());
  return U(c);
}
FN(renderBundleFinish) {
  wgpu::RenderBundleDescriptor desc{};
  const std::string label = str(c, get(c, ARG(0), "label"));
  desc.label = sv(label);
  return wrapHandle(c, K::RenderBundle, SELF_H(wgpu::RenderBundleEncoder).Finish(&desc));
}
template <K kind> FN(passSetVertexBuffer) {
  auto* b = asObj<BufferObj>(c, ARG(1));
  renderCommands<kind>(SELF).SetVertexBuffer((uint32_t)num(c, ARG(0)), b ? b->buffer : nullptr, (uint64_t)num(c, ARG(2)), undef(c, ARG(3)) ? wgpu::kWholeSize : (uint64_t)num(c, ARG(3)));
  return U(c);
}
template <K kind> FN(passSetIndexBuffer) {
  renderCommands<kind>(SELF).SetIndexBuffer(asObj<BufferObj>(c, ARG(0))->buffer, fastIndexFormat(c, ARG(1), wgpu::IndexFormat::Uint16), (uint64_t)num(c, ARG(2)), undef(c, ARG(3)) ? wgpu::kWholeSize : (uint64_t)num(c, ARG(3)));
  return U(c);
}
template <K kind> FN(passDraw) { renderCommands<kind>(SELF).Draw((uint32_t)num(c, ARG(0)), (uint32_t)num(c, ARG(1), 1), (uint32_t)num(c, ARG(2)), (uint32_t)num(c, ARG(3))); return U(c); }
template <K kind> FN(passDrawIndexed) { renderCommands<kind>(SELF).DrawIndexed((uint32_t)num(c, ARG(0)), (uint32_t)num(c, ARG(1), 1), (uint32_t)num(c, ARG(2)), (int32_t)num(c, ARG(3)), (uint32_t)num(c, ARG(4))); return U(c); }
template <K kind> FN(passDrawIndirect) { renderCommands<kind>(SELF).DrawIndirect(asObj<BufferObj>(c, ARG(0))->buffer, (uint64_t)num(c, ARG(1))); return U(c); }
template <K kind> FN(passDrawIndexedIndirect) { renderCommands<kind>(SELF).DrawIndexedIndirect(asObj<BufferObj>(c, ARG(0))->buffer, (uint64_t)num(c, ARG(1))); return U(c); }
FN(passSetViewport) { SELF_H(wgpu::RenderPassEncoder).SetViewport(num(c, ARG(0)), num(c, ARG(1)), num(c, ARG(2)), num(c, ARG(3)), num(c, ARG(4)), num(c, ARG(5), 1)); return U(c); }
FN(passSetScissorRect) { SELF_H(wgpu::RenderPassEncoder).SetScissorRect((uint32_t)num(c, ARG(0)), (uint32_t)num(c, ARG(1)), (uint32_t)num(c, ARG(2)), (uint32_t)num(c, ARG(3))); return U(c); }
FN(passSetBlendConstant) { wgpu::Color col = color(c, ARG(0)); SELF_H(wgpu::RenderPassEncoder).SetBlendConstant(&col); return U(c); }
FN(passSetStencilReference) { SELF_H(wgpu::RenderPassEncoder).SetStencilReference((uint32_t)num(c, ARG(0))); return U(c); }
FN(passEnd) { if (SELF->kind == K::RenderPassEncoder) SELF_H(wgpu::RenderPassEncoder).End(); else SELF_H(wgpu::ComputePassEncoder).End(); return U(c); }
FN(passDispatch) { SELF_H(wgpu::ComputePassEncoder).DispatchWorkgroups((uint32_t)num(c, ARG(0)), (uint32_t)num(c, ARG(1), 1), (uint32_t)num(c, ARG(2), 1)); return U(c); }
FN(passDispatchIndirect) { SELF_H(wgpu::ComputePassEncoder).DispatchWorkgroupsIndirect(asObj<BufferObj>(c, ARG(0))->buffer, (uint64_t)num(c, ARG(1))); return U(c); }
FN(noop) { return U(c); }

// ---------- canvas context ----------
void expireCanvasTexture(JSContextRef c, JSObjectRef context, CanvasObj* canvas) {
  if (canvas->current && canvas->clearHTML) asObj<TextureObj>(c, canvas->current)->texture.Destroy();
  canvas->current = nullptr;
  JSObjectSetPropertyForKey(c, context, KSTR("__peachLayerFrame"), U(c), kJSPropertyAttributeNone, nullptr);
}
void releasePendingSurface(JSContextRef c, JSObjectRef context, CanvasObj* canvas) {
  JSValueUnprotect(c, canvas->current);
  canvas->current = nullptr;
  JSValueUnprotect(c, context);
}
void resetCanvasTexture(JSContextRef c, JSObjectRef context, CanvasObj* canvas) {
  if (!canvas->acquire && !canvas->presentHTML) {
    if (canvas->current) {
      std::erase(gPendingPresent, std::pair{context, canvas});
      releasePendingSurface(c, context, canvas);
    }
    canvas->surface = nullptr;
    return;
  }
  expireCanvasTexture(c, context, canvas);
  if (canvas->pendingLayerFrame && std::erase(gPendingLayerPresent, std::pair{context, canvas})) {
    canvas->pendingLayerFrame = false;
    JSValueUnprotect(c, context);
  }
  if (canvas->clearHTML) canvas->clearHTML(canvas->device.Get());
}
FN(canvasConfigure) {
  auto* cv = SELF_AS(CanvasObj);
  JSValueRef d = ARG(0);
  JSValueRef device = get(c, d, "device");
  if (!JSValueIsObjectOfClass(c, device, gClasses[(int)K::Device]))
    return throwErr(c, exc, "configure requires a GPUDevice");
  auto* dev = asObj<DeviceObj>(c, device);
  if (cv->acquire && dev->device.Get() != cv->device.Get())
    return throwErr(c, exc, "layer context requires the host's device");
  wgpu::SurfaceConfiguration& cfg = cv->config;
  cfg = {};
  cfg.device = dev->device;
  if (cv->presentHTML) cv->device = dev->device;
  cfg.format = kFormat(c, get(c, d, "format"), TF::BGRA8Unorm);
  if (cv->acquire && cfg.format != TF::BGRA8Unorm)
    return throwErr(c, exc, "layer context requires bgra8unorm");
  cfg.usage = (wgpu::TextureUsage)(uint64_t)num(c, get(c, d, "usage"), (double)(uint64_t)wgpu::TextureUsage::RenderAttachment);
  // textures report the usage the caller asked for; drawables stay readable (framebufferOnly
  // off) because the page reads presented frames, as it reads a browser's placeholder canvas
  cv->usage = (uint64_t)cfg.usage;
  cfg.usage |= wgpu::TextureUsage::CopySrc;
  cfg.alphaMode = kAlpha(c, get(c, d, "alphaMode"), wgpu::CompositeAlphaMode::Opaque);
  cfg.presentMode = wgpu::PresentMode::Fifo;
  cv->format = cfg.format; cv->configured = true;
  if (!cv->acquire || cv->dimensions) resetCanvasTexture(c, self, cv);
  return U(c);
}
FN(canvasGetCurrentTexture) {
  auto* cv = SELF_AS(CanvasObj);
  uint32_t width = 0, height = 0;
  if (cv->dimensions && !cv->dimensions(&width, &height))
    return throwErr(c, exc, "layer is detached");
  if (cv->current) {
    const auto* current = asObj<TextureObj>(c, cv->current);
    if (!cv->dimensions || (current->width == width && current->height == height)) return cv->current;
    expireCanvasTexture(c, self, cv);
  }
  if (!cv->configured) return throwErr(c, exc, "canvas context is not configured");
  if (cv->acquire || cv->presentHTML) {
    const bool empty = cv->dimensions && (!width || !height);
    wgpu::Texture texture;
    if (empty || cv->presentHTML) {
      wgpu::TextureDescriptor desc;
      desc.size = {width, height, 1};
      desc.format = cv->format;
      desc.usage = static_cast<wgpu::TextureUsage>(cv->usage);
      if (cv->presentHTML && !empty) desc.usage |= wgpu::TextureUsage::TextureBinding;
      texture = cv->device.CreateTexture(&desc);
    } else {
      texture = wgpu::Texture(cv->acquire(cv->config.alphaMode == wgpu::CompositeAlphaMode::Opaque));
    }
    if (!texture) return throwErr(c, exc, "layer has no texture");
    auto* t = new TextureObj();
    t->texture = texture;
    t->width = empty ? width : texture.GetWidth();
    t->height = empty ? height : texture.GetHeight();
    t->format = empty ? cv->format : texture.GetFormat();
    t->usage = (empty || cv->presentHTML) ? cv->usage : uint64_t(texture.GetUsage());
    t->borrowed = cv->acquire && !empty;
    cv->presentableLayerFrame = !empty;
    cv->current = wrap(c, t);
    JSObjectSetPropertyForKey(c, self, KSTR("__peachLayerFrame"), cv->current, kJSPropertyAttributeNone, nullptr);
    if (cv->requestFrame && !cv->pendingLayerFrame) {
      cv->pendingLayerFrame = true;
      JSValueProtect(c, self);
      gPendingLayerPresent.emplace_back(self, cv);
      cv->requestFrame();
    }
    return cv->current;
  }
#ifdef __APPLE__
  if (!cv->surface) {
    cv->surface = peach::apple::CanvasSurface::makeSurface(gInstance, cv->layer);
    cv->config.width = std::max(1u, cv->width); cv->config.height = std::max(1u, cv->height);
    cv->surface.Configure(&cv->config);
  }
#endif
  wgpu::SurfaceTexture st{};
  cv->surface.GetCurrentTexture(&st);
  if (!st.texture) return throwErr(c, exc, "surface has no texture");
  auto* t = new TextureObj();
  t->texture = st.texture; t->width = cv->config.width; t->height = cv->config.height; t->format = cv->format; t->usage = cv->usage;
  cv->current = wrap(c, t); JSValueProtect(c, cv->current);
  JSValueProtect(c, self);
  gPendingPresent.emplace_back(self, cv);
  return cv->current;
}
FN(canvasUnconfigure) {
  auto* cv = SELF_AS(CanvasObj);
  if (cv->presentHTML) cv->device = nullptr;
  cv->config = {};
  cv->configured = false;
  resetCanvasTexture(c, self, cv);
  return U(c);
}
FN(canvasPresentLayer) {
  auto* cv = SELF_AS(CanvasObj);
  if (!cv->current) return throwErr(c, exc, "layer has no acquired frame");
  cv->current = nullptr;
  JSObjectSetPropertyForKey(c, self, KSTR("__peachLayerFrame"), U(c), kJSPropertyAttributeNone, nullptr);
  if (!cv->present()) return throwErr(c, exc, "layer could not present its frame");
  return U(c);
}

#ifdef __APPLE__
// ---------- IOSurface import ----------
// an imported surface's one access: begun at import, ended at the end of its task
MTLSharedEventListener* surfaceFenceListener() {
  static MTLSharedEventListener* listener = [[MTLSharedEventListener alloc] initWithDispatchQueue:dispatch_queue_create("dev.contrast.webgpu.surface-fences", DISPATCH_QUEUE_SERIAL)];
  return listener;
}
// the texture expires, and completed runs once the gpu reaches every fence dawn exported for the access. an
// access that cannot end, or a fence no host event carries, certifies nothing: its reader stays quarantined
void endSurfaceAccess(const SurfaceAccess& access) {
  wgpu::SharedTextureMemoryEndAccessState state{};
  bool ended = access.memory.EndAccess(access.texture, &state) == wgpu::Status::Success;
  access.texture.Destroy();
  if (!ended) { NSLog(@"webgpu: an imported IOSurface's access did not end; its reader stays quarantined"); return; }
  SurfaceFences fences;
  if (!exportFences(state, &fences)) {
    NSLog(@"webgpu: an imported IOSurface's fence is no shared event; its reader stays quarantined");
    return;
  }
  auto pending = std::make_shared<std::atomic<size_t>>(fences.size() + 1);
  void (^completed)(void) = access.completed;
  void (^arrive)(void) = ^{ if (pending->fetch_sub(1) == 1) completed(); };
  for (auto& [event, value] : fences) [event notifyListener:surfaceFenceListener() atValue:value block:^(id<MTLSharedEvent>, uint64_t) { arrive(); }];
  arrive();
}
void endSurfaceAccesses() {
  std::vector<SurfaceAccess> ending;
  ending.swap(gSurfaceAccesses);
  for (const SurfaceAccess& access : ending) endSurfaceAccess(access);
}
#endif

// ---------- class table ----------
JSValueRef unused(JSContextRef c, JSObjectRef, JSStringRef, JSValueRef*) { return JSValueMakeUndefined(c); }
void finalize(JSObjectRef o) {
  Obj* obj = (Obj*)JSObjectGetPrivate(o);
  if (!obj) return;
  switch (obj->kind) {
    case K::GPU: delete obj; break;
    case K::Adapter: delete static_cast<HandleObj<wgpu::Adapter>*>(obj); break;
    case K::Device: delete static_cast<DeviceObj*>(obj); break;
    case K::Queue: delete static_cast<QueueObj*>(obj); break;
    case K::Buffer:
      decltype(gBufferCache)::retire(o);
      delete static_cast<BufferObj*>(obj);
      break;
    case K::Texture: delete static_cast<TextureObj*>(obj); break;
    case K::TextureView: delete static_cast<HandleObj<wgpu::TextureView>*>(obj); break;
    case K::Sampler: delete static_cast<HandleObj<wgpu::Sampler>*>(obj); break;
    case K::BindGroup:
      decltype(gBindGroupCache)::retire(o);
      delete static_cast<HandleObj<wgpu::BindGroup>*>(obj);
      break;
    case K::BindGroupLayout: delete static_cast<HandleObj<wgpu::BindGroupLayout>*>(obj); break;
    case K::PipelineLayout: delete static_cast<HandleObj<wgpu::PipelineLayout>*>(obj); break;
    case K::ShaderModule: delete static_cast<HandleObj<wgpu::ShaderModule>*>(obj); break;
    case K::RenderPipeline:
      decltype(gPipelineCache)::retire(o);
      delete static_cast<HandleObj<wgpu::RenderPipeline>*>(obj);
      break;
    case K::ComputePipeline: delete static_cast<HandleObj<wgpu::ComputePipeline>*>(obj); break;
    case K::CommandEncoder: delete static_cast<HandleObj<wgpu::CommandEncoder>*>(obj); break;
    case K::CommandBuffer: delete static_cast<HandleObj<wgpu::CommandBuffer>*>(obj); break;
    case K::RenderPassEncoder: delete static_cast<HandleObj<wgpu::RenderPassEncoder>*>(obj); break;
    case K::ComputePass: delete static_cast<HandleObj<wgpu::ComputePassEncoder>*>(obj); break;
    case K::RenderBundleEncoder: delete static_cast<HandleObj<wgpu::RenderBundleEncoder>*>(obj); break;
    case K::RenderBundle: delete static_cast<HandleObj<wgpu::RenderBundle>*>(obj); break;
    case K::QuerySet: delete static_cast<HandleObj<wgpu::QuerySet>*>(obj); break;
    case K::Canvas: delete static_cast<CanvasObj*>(obj); break;
    case K::COUNT: delete obj; break;
  }
}

void makeClass(K k, const char* name, std::vector<JSStaticFunction> fns, std::vector<JSStaticValue> vals = {}) {
  auto* f = new std::vector<JSStaticFunction>(std::move(fns)); f->push_back({nullptr, nullptr, 0});
  auto* v = new std::vector<JSStaticValue>(std::move(vals)); v->push_back({nullptr, nullptr, nullptr, 0});
  JSClassDefinition def = kJSClassDefinitionEmpty;
  def.className = name; def.staticFunctions = f->data(); def.staticValues = v->data(); def.finalize = finalize;
  gClasses[(int)k] = JSClassCreate(&def);
  gClassDefs[(int)k] = {name, f};
}
// webidl operations are writable and configurable, as in a browser, where a page may replace a method on
// an instance (the pipeline compiler wraps the device's creates); readonly attributes stay RO
constexpr unsigned OP = kJSPropertyAttributeNone;
constexpr unsigned RO = kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete;

void makeClasses() {
  if (gClasses[(int)K::GPU]) return;
  makeClass(K::GPU, "GPU", {{"requestAdapter", gpuRequestAdapter, OP}, {"getPreferredCanvasFormat", gpuPreferredFormat, OP}});
  makeClass(K::Adapter, "GPUAdapter", {{"requestDevice", adapterRequestDevice, OP}});
  makeClass(K::Device, "GPUDevice", {
    {"createBuffer", deviceCreateBuffer, OP}, {"createTexture", deviceCreateTexture, OP}, {"createSampler", deviceCreateSampler, OP},
    {"createBindGroupLayout", deviceCreateBindGroupLayout, OP}, {"createPipelineLayout", deviceCreatePipelineLayout, OP},
    {"createBindGroup", deviceCreateBindGroup, OP}, {"createShaderModule", deviceCreateShaderModule, OP},
    {"createRenderPipeline", deviceCreateRenderPipeline, OP}, {"createRenderPipelineAsync", deviceCreateRenderPipelineAsync, OP},
    {"createComputePipeline", deviceCreateComputePipeline, OP}, {"createComputePipelineAsync", deviceCreateComputePipelineAsync, OP}, {"createCommandEncoder", deviceCreateCommandEncoder, OP},
    {"createRenderBundleEncoder", deviceCreateRenderBundleEncoder, OP}, {"createQuerySet", deviceCreateQuerySet, OP}, {"pushErrorScope", devicePushErrorScope, OP}, {"popErrorScope", devicePopErrorScope, OP},
    {"addEventListener", deviceAddEventListener, OP}, {"removeEventListener", deviceRemoveEventListener, OP}, {"destroy", deviceDestroy, OP}});
  makeClass(K::Queue, "GPUQueue", {{"submit", queueSubmit, OP}, {"writeBuffer", queueWriteBuffer, OP}, {"writeTexture", queueWriteTexture, OP}, {"copyExternalImageToTexture", queueCopyExternalImageToTexture, OP}, {"onSubmittedWorkDone", queueOnSubmittedWorkDone, OP}});
  makeClass(K::Buffer, "GPUBuffer", {{"mapAsync", bufferMapAsync, OP}, {"getMappedRange", bufferGetMappedRange<false>, OP}, {"unmap", bufferUnmap, OP}, {"destroy", bufferDestroy, OP}},
    {{"size", bufferSize, nullptr, RO}, {"usage", bufferUsage, nullptr, RO}, {"mapState", bufferMapState, nullptr, RO}});
  makeClass(K::Texture, "GPUTexture", {{"createView", textureCreateView, OP}, {"destroy", textureDestroy, OP}},
    {{"width", texWidth, nullptr, RO}, {"height", texHeight, nullptr, RO}, {"depthOrArrayLayers", texDepth, nullptr, RO}, {"mipLevelCount", texMips, nullptr, RO},
     {"sampleCount", texSamples, nullptr, RO}, {"usage", texUsage, nullptr, RO}, {"format", texFormat, nullptr, RO}, {"dimension", texDimension, nullptr, RO}});
  makeClass(K::TextureView, "GPUTextureView", {});
  makeClass(K::Sampler, "GPUSampler", {});
  makeClass(K::BindGroup, "GPUBindGroup", {});
  makeClass(K::BindGroupLayout, "GPUBindGroupLayout", {});
  makeClass(K::PipelineLayout, "GPUPipelineLayout", {});
  makeClass(K::ShaderModule, "GPUShaderModule", {{"getCompilationInfo", shaderGetCompilationInfo, OP}});
  makeClass(K::RenderPipeline, "GPURenderPipeline", {{"getBindGroupLayout", pipelineGetBindGroupLayout, OP}});
  makeClass(K::ComputePipeline, "GPUComputePipeline", {{"getBindGroupLayout", pipelineGetBindGroupLayout, OP}});
  makeClass(K::CommandEncoder, "GPUCommandEncoder", {
    {"beginRenderPass", encoderBeginRenderPass, OP}, {"beginComputePass", encoderBeginComputePass, OP},
    {"copyBufferToBuffer", encoderCopyBufferToBuffer, OP}, {"copyBufferToTexture", encoderCopyBufferToTexture, OP},
    {"copyTextureToBuffer", encoderCopyTextureToBuffer, OP}, {"copyTextureToTexture", encoderCopyTextureToTexture, OP},
    {"clearBuffer", encoderClearBuffer, OP}, {"resolveQuerySet", encoderResolveQuerySet, OP}, {"finish", encoderFinish, OP}});
  makeClass(K::CommandBuffer, "GPUCommandBuffer", {});
  makeClass(K::RenderPassEncoder, "GPURenderPassEncoder", {
    {"setPipeline", passSetPipeline, OP}, {"setBindGroup", passSetBindGroup, OP}, {"setVertexBuffer", passSetVertexBuffer<K::RenderPassEncoder>, OP},
    {"setIndexBuffer", passSetIndexBuffer<K::RenderPassEncoder>, OP}, {"draw", passDraw<K::RenderPassEncoder>, OP}, {"drawIndexed", passDrawIndexed<K::RenderPassEncoder>, OP},
    {"drawIndirect", passDrawIndirect<K::RenderPassEncoder>, OP}, {"drawIndexedIndirect", passDrawIndexedIndirect<K::RenderPassEncoder>, OP}, {"setViewport", passSetViewport, OP},
    {"setScissorRect", passSetScissorRect, OP}, {"setBlendConstant", passSetBlendConstant, OP},
    {"setStencilReference", passSetStencilReference, OP}, {"executeBundles", passExecuteBundles, OP}, {"end", passEnd, OP}, {"pushDebugGroup", noop, OP}, {"popDebugGroup", noop, OP}, {"insertDebugMarker", noop, OP}});
  makeClass(K::ComputePass, "GPUComputePassEncoder", {
    {"setPipeline", passSetPipeline, OP}, {"setBindGroup", passSetBindGroup, OP}, {"dispatchWorkgroups", passDispatch, OP},
    {"dispatchWorkgroupsIndirect", passDispatchIndirect, OP}, {"end", passEnd, OP}});
  makeClass(K::RenderBundleEncoder, "GPURenderBundleEncoder", {
    {"setPipeline", passSetPipeline, OP}, {"setBindGroup", passSetBindGroup, OP},
    {"setVertexBuffer", passSetVertexBuffer<K::RenderBundleEncoder>, OP}, {"setIndexBuffer", passSetIndexBuffer<K::RenderBundleEncoder>, OP},
    {"draw", passDraw<K::RenderBundleEncoder>, OP}, {"drawIndexed", passDrawIndexed<K::RenderBundleEncoder>, OP},
    {"drawIndirect", passDrawIndirect<K::RenderBundleEncoder>, OP}, {"drawIndexedIndirect", passDrawIndexedIndirect<K::RenderBundleEncoder>, OP},
    {"finish", renderBundleFinish, OP}});
  makeClass(K::RenderBundle, "GPURenderBundle", {});
  makeClass(K::QuerySet, "GPUQuerySet", {{"destroy", noop, OP}});
  makeClass(K::Canvas, "GPUCanvasContext", {{"configure", canvasConfigure, OP}, {"getCurrentTexture", canvasGetCurrentTexture, OP}, {"unconfigure", canvasUnconfigure, OP}});
}

}  // namespace

#if !PEACH_WEBGPU_HOST_LAYERS
uint8_t* PeachWebGPUTypedArrayBytes(JSContextRef c, JSObjectRef view) {
  return arrayBytes(c, view, false);
}

static JSObjectRef makeInterfaceConstructor(JSGlobalContextRef ctx, const char* name, JSObjectRef proto,
                                            bool bindConstructorProp = true) {
  // JSObjectMakeConstructor creates a JSCallbackConstructor whose prototype property cannot be replaced
  // and fails typeof === 'function' / Function.prototype[Symbol.hasInstance]; JSObjectMakeFunction creates
  // a real JSFunction with a writable prototype that works with direct-webgpu method binding and instanceof.
  JSObjectRef ctor = JSObjectMakeFunction(ctx, S(name), 0, nullptr,
      S("throw new TypeError('Illegal constructor');"), nullptr, 1, nullptr);
  set(ctx, ctor, "prototype", proto);
  if (bindConstructorProp) set(ctx, proto, "constructor", ctor);
  return ctor;
}

static void installWebGpuPrototypes(JSGlobalContextRef ctx) {
  JSObjectRef global = JSContextGetGlobalObject(ctx);
  for (int i = 0; i < (int)K::COUNT; i++) {
    if (!gClassDefs[i].name) continue;
    JSObjectRef proto = JSObjectMake(ctx, nullptr, nullptr);
    for (const JSStaticFunction& fn : *gClassDefs[i].fns) {
      if (!fn.name) break;
      set(ctx, proto, fn.name, JSObjectMakeFunctionWithCallback(ctx, S(fn.name), fn.callAsFunction));
    }
    JSValueProtect(ctx, proto);
    gClassProtos[i] = proto;
    set(ctx, global, gClassDefs[i].name, makeInterfaceConstructor(ctx, gClassDefs[i].name, proto));
  }
  // featuresObject creates a Set, so GPUSupportedFeatures.prototype carries Set.prototype.has
  // without mutating Set.prototype.constructor.
  JSObjectRef setCtor = (JSObjectRef)JSObjectGetProperty(ctx, global, S("Set"), nullptr);
  JSObjectRef setProto = (JSObjectRef)get(ctx, setCtor, "prototype");
  set(ctx, global, "GPUSupportedFeatures",
      makeInterfaceConstructor(ctx, "GPUSupportedFeatures", setProto, false));
  const char* errorNames[3] = {"GPUValidationError", "GPUOutOfMemoryError", "GPUInternalError"};
  for (int i = 0; i < 3; i++) {
    JSObjectRef proto = JSObjectMake(ctx, nullptr, nullptr);
    JSValueProtect(ctx, proto);
    gErrorProtos[i] = proto;
    set(ctx, global, errorNames[i], makeInterfaceConstructor(ctx, errorNames[i], proto));
  }
}

JSObjectRef PeachWebGPUInstall(JSGlobalContextRef ctx, void (^post)(void (^task)(void))) {
  G = ctx;
  initContextConsts(ctx);
  gPost = PeachWebGPUBlockPost(post);
  // dawn_platform.cpp: async pipeline compiles run at user-initiated priority, as chrome runs them
  dawn::native::DawnInstanceDescriptor dawnDesc{};
  dawnDesc.platform = PeachDawnPlatform();
  wgpu::InstanceDescriptor idesc{};
  idesc.nextInChain = &dawnDesc;
  // an offscreen canvas's transferToImageBitmap waits on its readback (PeachWebGPUReadTexture)
  wgpu::InstanceFeatureName timedWait = wgpu::InstanceFeatureName::TimedWaitAny;
  idesc.requiredFeatureCount = 1; idesc.requiredFeatures = &timedWait;
  gInstance = wgpu::CreateInstance(&idesc);
  makeClasses();
  installWebGpuPrototypes(ctx);
  return wrap(ctx, new Obj(K::GPU));
}
#endif

static void installHostGlobals(JSGlobalContextRef ctx) {
  for (auto [name, kind] : {std::pair{"GPURenderBundleEncoder", K::RenderBundleEncoder},
                            std::pair{"GPURenderBundle", K::RenderBundle}}) {
    JSObjectRef constructor = JSObjectMakeConstructor(ctx, gClasses[(int)kind],
      [](JSContextRef c, JSObjectRef, size_t, const JSValueRef[], JSValueRef* exception) -> JSObjectRef {
        throwErr(c, exception, "Illegal constructor");
        return nullptr;
      });
    set(ctx, JSContextGetGlobalObject(ctx), name, constructor);
  }
  auto constants = [ctx](const char* name, std::initializer_list<std::pair<const char*, uint64_t>> values) {
    JSObjectRef object = JSObjectMake(ctx, nullptr, nullptr);
    for (auto [key, value] : values) set(ctx, object, key, JSValueMakeNumber(ctx, value));
    set(ctx, JSContextGetGlobalObject(ctx), name, object);
  };
  constants("GPUBufferUsage", {{"MAP_READ", WGPUBufferUsage_MapRead}, {"MAP_WRITE", WGPUBufferUsage_MapWrite},
    {"COPY_SRC", WGPUBufferUsage_CopySrc}, {"COPY_DST", WGPUBufferUsage_CopyDst},
    {"INDEX", WGPUBufferUsage_Index}, {"VERTEX", WGPUBufferUsage_Vertex}, {"UNIFORM", WGPUBufferUsage_Uniform},
    {"STORAGE", WGPUBufferUsage_Storage}, {"INDIRECT", WGPUBufferUsage_Indirect}, {"QUERY_RESOLVE", WGPUBufferUsage_QueryResolve}});
  constants("GPUTextureUsage", {{"COPY_SRC", WGPUTextureUsage_CopySrc}, {"COPY_DST", WGPUTextureUsage_CopyDst},
    {"TEXTURE_BINDING", WGPUTextureUsage_TextureBinding}, {"STORAGE_BINDING", WGPUTextureUsage_StorageBinding},
    {"RENDER_ATTACHMENT", WGPUTextureUsage_RenderAttachment},
    {"TRANSIENT_ATTACHMENT", WGPUTextureUsage_TransientAttachment}});
  constants("GPUShaderStage", {{"VERTEX", WGPUShaderStage_Vertex}, {"FRAGMENT", WGPUShaderStage_Fragment},
    {"COMPUTE", WGPUShaderStage_Compute}});
  constants("GPUColorWrite", {{"RED", WGPUColorWriteMask_Red}, {"GREEN", WGPUColorWriteMask_Green},
    {"BLUE", WGPUColorWriteMask_Blue}, {"ALPHA", WGPUColorWriteMask_Alpha}, {"ALL", WGPUColorWriteMask_All}});
  constants("GPUMapMode", {{"READ", WGPUMapMode_Read}, {"WRITE", WGPUMapMode_Write}});
}

JSObjectRef PeachWebGPUInstallHost(JSGlobalContextRef ctx, WGPUInstance instance, PeachWebGPUPost post,
    std::function<void(WGPUDevice)> beforeDeviceDestroy, WGPUDevice shared) {
  G = ctx;
  initContextConsts(ctx);
  gPost = std::move(post);
  gBeforeDeviceDestroy = std::move(beforeDeviceDestroy);
  gSharedDevice = wgpu::Device(shared);
  gInstance = shared ? gSharedDevice.GetAdapter().GetInstance() : wgpu::Instance(instance);
  makeClasses();
  installHostGlobals(ctx);
  return wrap(ctx, new Obj(K::GPU));
}

JSObjectRef PeachWebGPUWrapHostDevice(JSGlobalContextRef ctx, WGPUDevice raw, PeachWebGPUPost post) {
  const wgpu::Device device(raw);
  G = ctx;
  initContextConsts(ctx);
  gPost = std::move(post);
  gInstance = device.GetAdapter().GetInstance();
  makeClasses();
  installHostGlobals(ctx);
  return wrapDevice(ctx, device, true);
}

#define PEACH_GPU_HANDLE_STRUCT(wgpuKind, enumKind, objType, member) \
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPU##wgpuKind* out) { \
  const auto klass = gClasses[int(K::enumKind)]; \
  if (!klass || isNullish(value) || !JSValueIsObjectOfClass(context, value, klass)) return false; \
  auto* object = static_cast<objType*>(JSObjectGetPrivate((JSObjectRef)value)); \
  if (!object) return false; \
  *out = object->member.Get(); \
  return *out; \
}
#define PEACH_GPU_HANDLE_WRAP(wgpuKind, enumKind) \
  PEACH_GPU_HANDLE_STRUCT(wgpuKind, enumKind, HandleObj<wgpu::wgpuKind>, handle)
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPUDevice* out) {
  if (value && value == gCachedDeviceVal && gCachedDeviceHandle) { *out = gCachedDeviceHandle; return true; }
  const auto klass = gClasses[int(K::Device)];
  if (!klass || isNullish(value) || !JSValueIsObjectOfClass(context, value, klass)) return false;
  auto* object = static_cast<DeviceObj*>(JSObjectGetPrivate((JSObjectRef)value));
  if (!object) return false;
  *out = object->device.Get();
  return *out;
}
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPUQueue* out) {
  if (value && value == gCachedQueue.obj && gCachedQueue.handle) { *out = static_cast<WGPUQueue>(gCachedQueue.handle); return true; }
  const auto klass = gClasses[int(K::Queue)];
  if (!klass || isNullish(value) || !JSValueIsObjectOfClass(context, value, klass)) return false;
  auto* object = static_cast<QueueObj*>(JSObjectGetPrivate((JSObjectRef)value));
  if (!object) return false;
  *out = object->queue.Get();
  return *out;
}
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPUBuffer* out) {
  if (isNullish(value)) return false;
  if (gBufferCache.lookup(value, out)) return true;
  const auto klass = gClasses[int(K::Buffer)];
  if (!klass || !JSValueIsObjectOfClass(context, value, klass)) return false;
  auto* object = static_cast<BufferObj*>(JSObjectGetPrivate((JSObjectRef)value));
  if (!object) return false;
  *out = object->buffer.Get();
  if (*out) gBufferCache.insert(value, *out);
  return *out;
}
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPUBindGroup* out) {
  if (isNullish(value)) return false;
  if (gBindGroupCache.lookup(value, out)) return true;
  const auto klass = gClasses[int(K::BindGroup)];
  if (!klass || !JSValueIsObjectOfClass(context, value, klass)) return false;
  auto* object = static_cast<HandleObj<wgpu::BindGroup>*>(JSObjectGetPrivate((JSObjectRef)value));
  if (!object) return false;
  *out = object->handle.Get();
  if (*out) gBindGroupCache.insert(value, *out);
  return *out;
}
PEACH_GPU_HANDLE_WRAP(BindGroupLayout, BindGroupLayout)
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPURenderPipeline* out) {
  if (isNullish(value)) return false;
  if (gPipelineCache.lookup(value, out)) return true;
  const auto klass = gClasses[int(K::RenderPipeline)];
  if (!klass || !JSValueIsObjectOfClass(context, value, klass)) return false;
  auto* object = static_cast<HandleObj<wgpu::RenderPipeline>*>(JSObjectGetPrivate((JSObjectRef)value));
  if (!object) return false;
  *out = object->handle.Get();
  if (*out) gPipelineCache.insert(value, *out);
  return *out;
}
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPURenderPassEncoder* out) {
  if (value && value == gActivePass.obj && gActivePass.handle) {
    *out = static_cast<WGPURenderPassEncoder>(gActivePass.handle);
    return true;
  }
  const auto klass = gClasses[int(K::RenderPassEncoder)];
  if (!klass || isNullish(value) || !JSValueIsObjectOfClass(context, value, klass)) return false;
  auto* object = static_cast<HandleObj<wgpu::RenderPassEncoder>*>(JSObjectGetPrivate((JSObjectRef)value));
  if (!object) return false;
  *out = object->handle.Get();
  return *out;
}
PEACH_GPU_HANDLE_WRAP(ComputePipeline, ComputePipeline)
PEACH_GPU_HANDLE_WRAP(ComputePassEncoder, ComputePass)
bool PeachWebGPUReadHandle(JSContextRef context, JSValueRef value, WGPUCommandEncoder* out) {
  if (value && value == gActiveEnc.obj && gActiveEnc.handle) {
    *out = static_cast<WGPUCommandEncoder>(gActiveEnc.handle);
    return true;
  }
  const auto klass = gClasses[int(K::CommandEncoder)];
  if (!klass || isNullish(value) || !JSValueIsObjectOfClass(context, value, klass)) return false;
  auto* object = static_cast<HandleObj<wgpu::CommandEncoder>*>(JSObjectGetPrivate((JSObjectRef)value));
  if (!object) return false;
  *out = object->handle.Get();
  return *out;
}
PEACH_GPU_HANDLE_WRAP(CommandBuffer, CommandBuffer)
PEACH_GPU_HANDLE_WRAP(RenderBundleEncoder, RenderBundleEncoder)
PEACH_GPU_HANDLE_WRAP(RenderBundle, RenderBundle)
PEACH_GPU_HANDLE_WRAP(QuerySet, QuerySet)
PEACH_GPU_HANDLE_WRAP(Sampler, Sampler)
PEACH_GPU_HANDLE_STRUCT(Texture, Texture, TextureObj, texture)
PEACH_GPU_HANDLE_WRAP(TextureView, TextureView)
#undef PEACH_GPU_HANDLE_WRAP
#undef PEACH_GPU_HANDLE_STRUCT

static JSValueRef callChecked(JSContextRef c, K kind, JSValueRef selfVal, size_t argc, const JSValueRef* argv,
                              JSObjectCallAsFunctionCallback fn, JSValueRef* exc) {
  bool hit = (kind == K::Device && selfVal == gCachedDeviceVal && gCachedDeviceVal) ||
             (kind == K::Queue && selfVal == gCachedQueue.obj && gCachedQueue.obj) ||
             (kind == K::CommandEncoder && selfVal == gActiveEnc.obj && gActiveEnc.obj) ||
             (kind == K::RenderPassEncoder && selfVal == gActivePass.obj && gActivePass.obj);
  if (!hit && kind == K::Buffer) {
    WGPUBuffer h = nullptr;
    hit = gBufferCache.lookup(selfVal, &h);
  } else if (!hit && kind == K::RenderPipeline) {
    WGPURenderPipeline h = nullptr;
    hit = gPipelineCache.lookup(selfVal, &h);
  }
  if (!hit) {
    const auto klass = gClasses[int(kind)];
    if (!klass || isNullish(selfVal) || !JSValueIsObjectOfClass(c, selfVal, klass))
      return throwErr(c, exc, "invalid WebGPU handle");
  }
  return fn(c, nullptr, (JSObjectRef)selfVal, argc, argv, exc);
}

JSValueRef PeachWebGPUCallCreateCommandEncoder(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateCommandEncoder, exc);
}
JSValueRef PeachWebGPUCallBeginRenderPass(JSContextRef c, JSValueRef encoder, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::CommandEncoder, encoder, 1, &desc, encoderBeginRenderPass, exc);
}
JSValueRef PeachWebGPUCallBeginComputePass(JSContextRef c, JSValueRef encoder, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::CommandEncoder, encoder, 1, &desc, encoderBeginComputePass, exc);
}
JSValueRef PeachWebGPUCallEncoderFinish(JSContextRef c, JSValueRef encoder, JSValueRef* exc) {
  return callChecked(c, K::CommandEncoder, encoder, 0, nullptr, encoderFinish, exc);
}
JSValueRef PeachWebGPUCallCreateTextureView(JSContextRef c, JSValueRef texture, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Texture, texture, 1, &desc, textureCreateView, exc);
}
JSValueRef PeachWebGPUCallCreateTexture(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateTexture, exc);
}
JSValueRef PeachWebGPUCallCreateBuffer(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateBuffer, exc);
}
JSValueRef PeachWebGPUCallCreateBindGroup(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateBindGroup, exc);
}
JSValueRef PeachWebGPUCallCreateSampler(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateSampler, exc);
}
void PeachWebGPUCallDestroyBuffer(JSContextRef c, JSValueRef buffer, JSValueRef* exc) {
  callChecked(c, K::Buffer, buffer, 0, nullptr, bufferDestroy, exc);
}
void PeachWebGPUCallDestroyTexture(JSContextRef c, JSValueRef texture, JSValueRef* exc) {
  callChecked(c, K::Texture, texture, 0, nullptr, textureDestroy, exc);
}
void PeachWebGPUCallCopyTextureToTexture(JSContextRef c, JSValueRef encoder, JSValueRef src, JSValueRef dst, JSValueRef size, JSValueRef* exc) {
  JSValueRef argv[3] = {src, dst, size};
  callChecked(c, K::CommandEncoder, encoder, 3, argv, encoderCopyTextureToTexture, exc);
}
void PeachWebGPUCallCopyBufferToTexture(JSContextRef c, JSValueRef encoder, JSValueRef src, JSValueRef dst, JSValueRef size, JSValueRef* exc) {
  JSValueRef argv[3] = {src, dst, size};
  callChecked(c, K::CommandEncoder, encoder, 3, argv, encoderCopyBufferToTexture, exc);
}
void PeachWebGPUCallCopyTextureToBuffer(JSContextRef c, JSValueRef encoder, JSValueRef src, JSValueRef dst, JSValueRef size, JSValueRef* exc) {
  JSValueRef argv[3] = {src, dst, size};
  callChecked(c, K::CommandEncoder, encoder, 3, argv, encoderCopyTextureToBuffer, exc);
}
void PeachWebGPUCallWriteTexture(JSContextRef c, JSValueRef queue, JSValueRef dst, JSValueRef data, JSValueRef layout, JSValueRef size, JSValueRef* exc) {
  JSValueRef argv[4] = {dst, data, layout, size};
  callChecked(c, K::Queue, queue, 4, argv, queueWriteTexture, exc);
}
void PeachWebGPUCallExecuteBundles(JSContextRef c, JSValueRef pass, JSValueRef bundles, JSValueRef* exc) {
  callChecked(c, K::RenderPassEncoder, pass, 1, &bundles, passExecuteBundles, exc);
}
void PeachWebGPUCallSetBlendConstant(JSContextRef c, JSValueRef pass, JSValueRef colorVal, JSValueRef* exc) {
  callChecked(c, K::RenderPassEncoder, pass, 1, &colorVal, passSetBlendConstant, exc);
}
JSValueRef PeachWebGPUCallBundleFinish(JSContextRef c, JSValueRef bundleEncoder, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::RenderBundleEncoder, bundleEncoder, 1, &desc, renderBundleFinish, exc);
}
JSValueRef PeachWebGPUCallOnSubmittedWorkDone(JSContextRef c, JSValueRef queue, JSValueRef* exc) {
  return callChecked(c, K::Queue, queue, 0, nullptr, queueOnSubmittedWorkDone, exc);
}
JSValueRef PeachWebGPUCallPipelineBindGroupLayout(JSContextRef c, JSValueRef pipeline, double index, JSValueRef* exc) {
  JSValueRef idx = JSValueMakeNumber(c, index);
  return callChecked(c, K::RenderPipeline, pipeline, 1, &idx, pipelineGetBindGroupLayout, exc);
}
JSValueRef PeachWebGPUCallComputePipelineBindGroupLayout(JSContextRef c, JSValueRef pipeline, double index, JSValueRef* exc) {
  JSValueRef idx = JSValueMakeNumber(c, index);
  return callChecked(c, K::ComputePipeline, pipeline, 1, &idx, pipelineGetBindGroupLayout, exc);
}
void PeachWebGPUCallUnmapBuffer(JSContextRef c, JSValueRef buffer, JSValueRef* exc) {
  callChecked(c, K::Buffer, buffer, 0, nullptr, bufferUnmap, exc);
}
JSValueRef PeachWebGPUCallGetMappedRange(JSContextRef c, JSValueRef buffer, double offset, double size, JSValueRef* exc) {
  JSValueRef argv[2] = {JSValueMakeNumber(c, offset), JSValueMakeNumber(c, size)};
  return callChecked(c, K::Buffer, buffer, 2, argv, bufferGetMappedRange<true>, exc);
}
JSValueRef PeachWebGPUCallMapBuffer(JSContextRef c, JSValueRef buffer, double mode, double offset, bool hasSize, double size, JSValueRef* exc) {
  JSValueRef argv[3] = {JSValueMakeNumber(c, mode), JSValueMakeNumber(c, offset), hasSize ? JSValueMakeNumber(c, size) : U(c)};
  return callChecked(c, K::Buffer, buffer, hasSize ? 3 : 2, argv, bufferMapAsync, exc);
}
void PeachWebGPUCallCopyExternalImageToTexture(JSContextRef c, JSValueRef queue, JSValueRef src, JSValueRef dst, JSValueRef size, JSValueRef* exc) {
  JSValueRef argv[3] = {src, dst, size};
  callChecked(c, K::Queue, queue, 3, argv, queueCopyExternalImageToTexture, exc);
}
JSValueRef PeachWebGPUCallCreateRenderBundleEncoder(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateRenderBundleEncoder, exc);
}
JSValueRef PeachWebGPUCallCreateComputePipeline(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateComputePipeline, exc);
}
JSValueRef PeachWebGPUCallCreateQuerySet(JSContextRef c, JSValueRef device, JSValueRef desc, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 1, &desc, deviceCreateQuerySet, exc);
}
void PeachWebGPUCallPushErrorScope(JSContextRef c, JSValueRef device, JSValueRef filter, JSValueRef* exc) {
  callChecked(c, K::Device, device, 1, &filter, devicePushErrorScope, exc);
}
JSValueRef PeachWebGPUCallPopErrorScope(JSContextRef c, JSValueRef device, JSValueRef* exc) {
  return callChecked(c, K::Device, device, 0, nullptr, devicePopErrorScope, exc);
}
JSValueRef PeachWebGPUCallGetCompilationInfo(JSContextRef c, JSValueRef shader, JSValueRef* exc) {
  return callChecked(c, K::ShaderModule, shader, 0, nullptr, shaderGetCompilationInfo, exc);
}

JSObjectRef PeachWebGPUMakeHTMLCanvasContext(JSGlobalContextRef ctx,
    std::function<bool(uint32_t*, uint32_t*)> dimensions, PeachWebGPUTask requestFrame,
    std::function<void(WGPUDevice, WGPUTexture, bool)> present, std::function<void(WGPUDevice)> clear) {
  auto* cv = new CanvasObj();
  cv->dimensions = std::move(dimensions);
  cv->requestFrame = std::move(requestFrame);
  cv->presentHTML = std::move(present);
  cv->clearHTML = std::move(clear);
  return wrap(ctx, cv);
}

void PeachWebGPUResetHTMLCanvasContext(JSContextRef ctx, JSObjectRef context) {
  const auto canvasClass = gClasses[(int)K::Canvas];
  if (!canvasClass || !JSValueIsObjectOfClass(ctx, context, canvasClass)) return;
  auto* canvas = asObj<CanvasObj>(ctx, context);
  if (!canvas->clearHTML) return;
  resetCanvasTexture(ctx, context, canvas);
}

JSObjectRef PeachWebGPUMakeLayerContext(JSGlobalContextRef ctx, JSObjectRef device,
    std::function<WGPUTexture(bool)> acquire, std::function<bool()> present,
    std::function<bool(uint32_t*, uint32_t*)> dimensions, PeachWebGPUTask requestFrame) {
  auto* cv = new CanvasObj();
  if (!device) device = wrapDevice(ctx, gSharedDevice, true);
  cv->device = asObj<DeviceObj>(ctx, device)->device;
  cv->acquire = acquire;
  cv->present = present;
  cv->dimensions = dimensions;
  cv->requestFrame = requestFrame;
  JSObjectRef context = wrap(ctx, cv);
  set(ctx, context, "device", device);
  if (!requestFrame)
    set(ctx, context, "present", JSObjectMakeFunctionWithCallback(ctx, S("present"), canvasPresentLayer));
  return context;
}

void PeachWebGPUPresentLayerFrames(JSGlobalContextRef ctx) {
  decltype(gPendingLayerPresent) frames;
  frames.swap(gPendingLayerPresent);
  for (const auto& [context, canvas] : frames) {
    canvas->pendingLayerFrame = false;
    if (canvas->current) {
      if (canvas->presentableLayerFrame) {
        if (canvas->presentHTML) {
          auto texture = asObj<TextureObj>(ctx, canvas->current)->texture;
          canvas->presentHTML(canvas->device.Get(), texture.Get(),
            canvas->config.alphaMode == wgpu::CompositeAlphaMode::Opaque);
        } else {
          canvas->present();
        }
      }
      expireCanvasTexture(ctx, context, canvas);
    }
    JSValueUnprotect(ctx, context);
  }
}

#ifdef __APPLE__
JSObjectRef PeachWebGPUMakeCanvasContext(JSGlobalContextRef ctx, CAMetalLayer* layer, uint32_t width, uint32_t height) {
  auto* cv = new CanvasObj();
  cv->layer = layer; cv->width = width; cv->height = height;
  return wrap(ctx, cv);
}

void PeachWebGPUResizeCanvasContext(JSObjectRef canvas, uint32_t width, uint32_t height) {
  auto* cv = (CanvasObj*)JSObjectGetPrivate(canvas);
  if (cv->width == width && cv->height == height) return;
  resetCanvasTexture(G, canvas, cv);
  cv->width = width; cv->height = height;
}

void PeachWebGPUPresentAll(JSGlobalContextRef ctx, void (^(^presenting)(CAMetalLayer* layer))(void)) {
  for (const auto& [context, cv] : gPendingPresent) {
    void (^written)(void) = presenting(cv->layer);
    cv->config.device.GetQueue().OnSubmittedWorkDone(wgpu::CallbackMode::AllowSpontaneous, [written](wgpu::QueueWorkDoneStatus, wgpu::StringView) { written(); });
    cv->surface.Present();
    releasePendingSurface(ctx, context, cv);
  }
  gPendingPresent.clear();
}

JSValueRef PeachWebGPUImportIOSurface(JSContextRef c, JSValueRef device, IOSurfaceRef surface, void (^completed)(void), JSValueRef* exc) {
  WGPUDevice raw;
  auto it = PeachWebGPUReadHandle(c, device, &raw) ? gDevices.find(raw) : gDevices.end();
  if (it == gDevices.end() || it->second->wrapper != device || it->second->destroyed) {
    completed();
    return throwErr(c, exc, "an IOSurface imports only into a GPUDevice of this realm");
  }
  // the producer hands over a written frame: the cpu wrote it, so no producer fence
  std::string error;
  wgpu::Texture texture = importSurface(it->second->device, surface, {}, completed, &error);
  if (!texture) return throwErr(c, exc, error);
  auto* o = new TextureObj();
  o->texture = texture;
  o->width = texture.GetWidth(); o->height = texture.GetHeight(); o->format = texture.GetFormat(); o->usage = (uint64_t)texture.GetUsage();
  return wrap(c, o);
}

void PeachWebGPUInstallSurfaceFrames(JSContextRef c, JSObjectRef native) {
  JSObjectSetProperty(c, native, S("canvasFrames"), jstr(c, "surface"), 0, nullptr);
  auto def = [&](const char* name, JSObjectCallAsFunctionCallback fn) {
    JSObjectSetProperty(c, native, S(name), JSObjectMakeFunctionWithCallback(c, S(name), fn), 0, nullptr);
  };
  def("canvasSurfacePool", nCanvasSurfacePool); def("canvasSurfaceTexture", nCanvasSurfaceTexture);
  def("canvasSurfaceFrame", nCanvasSurfaceFrame); def("surfaceShare", nSurfaceShare);
  def("surfaceAdopt", nSurfaceAdopt); def("surfaceRelease", nSurfaceRelease); def("surfacePixels", nSurfacePixels);
}

thread_local double gLastProcessEvents = 0;

void PeachWebGPUProcessEvents() {
  if (!gSurfaceAccesses.empty()) endSurfaceAccesses();
  if (!gInstance) return;
  // every callback here is AllowSpontaneous; ProcessEvents only pumps Dawn Tick/cleanup, so
  // run immediately when presenting a frame and at most once per 120Hz frame otherwise
  const double now = CACurrentMediaTime();
  if (!gPendingPresent.empty() || !gPendingLayerPresent.empty() || now - gLastProcessEvents >= 0.008) {
    gLastProcessEvents = now;
    gInstance.ProcessEvents();
  }
}

JSObjectRef PeachWebGPUMakeSurfaceBitmap(JSContextRef c, IOSurfaceRef surface,
    void* sharedEvent, uint64_t signaledValue, bool opaque) {
  SurfaceFences fences;
  if (sharedEvent) fences.emplace_back((__bridge id<MTLSharedEvent>)sharedEvent, signaledValue);
  JSObjectRef frameObj = JSObjectMake(c, frameClass(),
      new FrameRef(std::make_shared<SurfaceFrame>(surface, std::move(fences), opaque)));
  JSObjectRef bitmap = JSObjectMake(c, nullptr, nullptr);
  set(c, bitmap, "width", JSValueMakeNumber(c, (double)IOSurfaceGetWidth(surface)));
  set(c, bitmap, "height", JSValueMakeNumber(c, (double)IOSurfaceGetHeight(surface)));
  set(c, bitmap, "__surface", frameObj);
  set(c, bitmap, "close", JSObjectMakeFunctionWithCallback(c, S("close"),
      [](JSContextRef ctx, JSObjectRef, JSObjectRef self, size_t, const JSValueRef[], JSValueRef*) -> JSValueRef {
        JSValueRef s = get(ctx, self, "__surface");
        if (!undef(ctx, s) && JSValueIsObjectOfClass(ctx, s, frameClass())) {
          ((FrameRef*)JSObjectGetPrivate((JSObjectRef)s))->reset();
        }
        set(ctx, self, "width", JSValueMakeNumber(ctx, 0));
        set(ctx, self, "height", JSValueMakeNumber(ctx, 0));
        return U(ctx);
      }));
  return bitmap;
}
#else
JSObjectRef PeachWebGPUMakePixelBitmap(JSContextRef c, uint32_t width, uint32_t height,
    std::vector<uint8_t> rgba, bool opaque) {
  auto* holder = new NativeBitmap{width, height, std::move(rgba), opaque};
  JSObjectRef surfaceObj = JSObjectMake(c, nativeBitmapClass(), holder);
  JSObjectRef bitmap = JSObjectMake(c, nullptr, nullptr);
  set(c, bitmap, "width", JSValueMakeNumber(c, (double)width));
  set(c, bitmap, "height", JSValueMakeNumber(c, (double)height));
  set(c, bitmap, "__surface", surfaceObj);
  set(c, bitmap, "close", JSObjectMakeFunctionWithCallback(c, S("close"),
      [](JSContextRef ctx, JSObjectRef, JSObjectRef self, size_t, const JSValueRef[], JSValueRef*) -> JSValueRef {
        JSValueRef s = get(ctx, self, "__surface");
        if (!undef(ctx, s) && JSValueIsObjectOfClass(ctx, s, nativeBitmapClass())) {
          auto* nb = (NativeBitmap*)JSObjectGetPrivate((JSObjectRef)s);
          nb->rgba.clear();
          nb->rgba.shrink_to_fit();
          nb->width = 0;
          nb->height = 0;
        }
        set(ctx, self, "width", JSValueMakeNumber(ctx, 0));
        set(ctx, self, "height", JSValueMakeNumber(ctx, 0));
        return U(ctx);
      }));
  return bitmap;
}
#endif

JSValueRef PeachWebGPUReadTexture(JSContextRef c, JSObjectRef, JSObjectRef, size_t argc, const JSValueRef argv[], JSValueRef* exc) {
  auto* dev = asObj<DeviceObj>(c, ARG(0));
  auto* tex = asObj<TextureObj>(c, ARG(1));
  uint32_t w = tex->width, h = tex->height, bytesPerRow = (w * 4 + 255) / 256 * 256;
  wgpu::BufferDescriptor bd{};
  bd.size = (uint64_t)bytesPerRow * h; bd.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
  wgpu::Buffer buffer = dev->device.CreateBuffer(&bd);
  wgpu::CommandEncoder encoder = dev->device.CreateCommandEncoder();
  wgpu::TexelCopyTextureInfo src{}; src.texture = tex->texture;
  wgpu::TexelCopyBufferInfo dst{}; dst.buffer = buffer; dst.layout.bytesPerRow = bytesPerRow; dst.layout.rowsPerImage = h;
  wgpu::Extent3D size{w, h, 1};
  encoder.CopyTextureToBuffer(&src, &dst, &size);
  wgpu::CommandBuffer commands = encoder.Finish();
  dev->device.GetQueue().Submit(1, &commands);
  bool mapped = false;
  wgpu::FutureWaitInfo wait{buffer.MapAsync(wgpu::MapMode::Read, 0, bd.size, wgpu::CallbackMode::WaitAnyOnly,
    [&mapped](wgpu::MapAsyncStatus s, wgpu::StringView) { mapped = s == wgpu::MapAsyncStatus::Success; })};
  gInstance.WaitAny(1, &wait, UINT64_MAX);
  if (!mapped) {
    buffer.Destroy();
    return throwErr(c, exc, "transferToImageBitmap: the canvas readback failed");
  }
  const uint8_t* rows = (const uint8_t*)buffer.GetConstMappedRange(0, bd.size);
  uint8_t* pixels = (uint8_t*)malloc((size_t)w * h * 4);
  for (uint32_t y = 0; y < h; y++) memcpy(pixels + (size_t)y * w * 4, rows + (size_t)y * bytesPerRow, (size_t)w * 4);
  buffer.Unmap();
  buffer.Destroy();
  JSValueRef out = JSObjectMakeTypedArrayWithBytesNoCopy(c, kJSTypedArrayTypeUint8Array, pixels, (size_t)w * h * 4,
    [](void* bytes, void*) { free(bytes); }, nullptr, exc);
  JSObjectCallAsFunction(c, (JSObjectRef)ARG(3), nullptr, 1, &out, exc);
  return U(c);
}

static void clearHandleCaches(JSGlobalContextRef ctx) {
  clearActiveSlot(ctx, gActiveEnc);
  clearActiveSlot(ctx, gActivePass);
  gBufferCache.clear();
  gBindGroupCache.clear();
  gPipelineCache.clear();
}

void PeachWebGPUReduceMemory(JSGlobalContextRef ctx) {
  clearHandleCaches(ctx);
  JSGarbageCollect(ctx);
  for (auto [device, dev] : gDevices)
    if (!dev->destroyed && !dev->borrowed) dawn::native::ReduceMemoryUsage(device);
}

void PeachWebGPUClose(JSGlobalContextRef ctx) {
  // a closing realm's devices finish their gpu work and complete every callback still in flight
  // before this returns, so no dawn thread posts to the realm afterwards
  for (auto& [device, dev] : gDevices) {
    if (dev->borrowed) finishDeviceViews(device);
    else destroyDevice(*dev);
  }
  // destroyed devices are idle, so the fences of imports still in flight are already reached
#ifdef __APPLE__
  endSurfaceAccesses();
#endif
  for (const auto& [context, canvas] : gPendingPresent) releasePendingSurface(ctx, context, canvas);
  gPendingPresent.clear();
  for (const auto& [context, canvas] : gPendingLayerPresent) {
    canvas->current = nullptr;
    JSValueUnprotect(ctx, context);
  }
  gPendingLayerPresent.clear();
  for (auto& [_, dev] : gDevices) releaseDevice(ctx, dev);
  gDevices.clear();
  gSharedDevice = nullptr;
  for (JSObjectRef& proto : gClassProtos) {
    if (proto) JSValueUnprotect(ctx, proto);
    proto = nullptr;
  }
  for (JSObjectRef& proto : gErrorProtos) {
    if (proto) JSValueUnprotect(ctx, proto);
    proto = nullptr;
  }
  clearHandleCaches(ctx);
  gRanges = {};
  for (JSValueRef k : gProtectedKeys) JSValueUnprotect(ctx, k);
  gProtectedKeys.clear();
  ++gKeyEpoch;
  gUndef = nullptr;
  gNull = nullptr;
#ifdef __APPLE__
  gLastProcessEvents = 0;
#endif
  for (Deferred* d : gUnsettled) releaseDeferred(ctx, d);
  gUnsettled.clear();
  gPost = {};
  gBeforeDeviceDestroy = {};
  gInstance = nullptr;
  G = nullptr;
}

void PeachWebGPUPrewarmCache() { peach::gpu::prewarmDawnCache(); }
