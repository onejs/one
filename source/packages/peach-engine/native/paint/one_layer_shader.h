#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

#include "include/core/SkMatrix.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;
class SkShader;
class SkSurface;

namespace peach::one_layer_shader {

enum class Sampling : uint8_t {
  None = 0,
  Backdrop = 1,
  Content = 2,
};

struct HostCallbacks {
  int (*resolveSlot)(uint64_t node) = nullptr;
  bool (*readValue)(void* core, uint64_t value, double out[4]) = nullptr;
  void (*invalidateSlot)(int slot) = nullptr;
  void (*requestFrame)(uint64_t surface) = nullptr;
};

void setHostCallbacks(const HostCallbacks& callbacks);

// Host op entry points matching One's __peachCall('layerShader*') contract.
bool configure(void* core, uint64_t surface, uint64_t node, std::string_view wgsl,
               Sampling sampling, size_t byteLength, bool animated);
void setAnimated(uint64_t node, bool active);
bool writeUniforms(uint64_t node, const void* bytes, size_t size);
bool bindValue(uint64_t node, uint32_t offset, uint64_t value, uint32_t components);
bool setEffect(uint64_t node, uint64_t contentNode, bool prepare, bool active,
               uint64_t activeValue, bool automatic);

// Scene stream transport between tenant and compositor workers.
std::vector<uint8_t> pack(int slot);
void receive(int slot, const uint8_t* bytes, size_t length, int (*resolveNode)(uint64_t),
             int& outOldContentSlot, int& outNewContentSlot);

// Frame and lifecycle hooks called from one_surface.cpp and scene_slots.cpp.
void onFrame(uint64_t surface, double timeMs);
bool hasAnimated(uint64_t surface);
void retireNode(uint64_t node);
void retireSlot(int slot);
void destroySurface(uint64_t surface);
void reset();

// Paint walk hooks called from walk.cpp.
bool hasAny();
bool hasShader(int slot);
SkSurface* beginContentCapture(int contentSlot, double w, double h, double dpr,
                               int& outShaderSlot);
void endContentCapture(int shaderSlot, const SkMatrix& contentToDevice,
                       const SkRect& contentLocalRect);

// Returns true when the shader is animated and needs another compositor frame.
bool paint(SkCanvas* canvas, int slot, double x, double y, double w, double h,
           const double radii[4], double dpr, double frameMs,
           const std::function<sk_sp<SkShader>(const SkRect&)>& captureBackdrop);

}  // namespace peach::one_layer_shader
