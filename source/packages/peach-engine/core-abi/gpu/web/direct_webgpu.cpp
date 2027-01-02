#include <webgpu/webgpu.h>
#include <wasi/api.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#define WEBGPU_IMPORT(name) __attribute__((import_module("env"), import_name("peach_gpu_" #name)))

using Ref = __externref_t;
static Ref values[0];
static Ref objects[0];

namespace {
extern "C" {
Ref WEBGPU_IMPORT(bootstrapValue) bootstrapValue(const char*, size_t, bool);
Ref WEBGPU_IMPORT(getIndex) getIndex(Ref, uint32_t);
Ref WEBGPU_IMPORT(getValue) getValue(Ref, Ref);
double WEBGPU_IMPORT(getNumber) getNumber(Ref, Ref);
bool WEBGPU_IMPORT(setValue) setValue(Ref, Ref, Ref);
bool WEBGPU_IMPORT(setNumber) setNumber(Ref, Ref, double);
bool WEBGPU_IMPORT(setIndex) setIndex(Ref, uint32_t, Ref);
bool WEBGPU_IMPORT(setIndexNumber) setIndexNumber(Ref, uint32_t, double);
bool WEBGPU_IMPORT(sameValue) sameValue(Ref, Ref);
Ref WEBGPU_IMPORT(apply) apply(Ref, Ref, Ref);
Ref WEBGPU_IMPORT(construct) construct(Ref, Ref);
Ref WEBGPU_IMPORT(subarray) subarray(Ref, double, double);
Ref WEBGPU_IMPORT(slice) slice(Ref, double, double);
Ref WEBGPU_IMPORT(decode) decode(Ref);
double WEBGPU_IMPORT(monotonicNow) monotonicNow();
double WEBGPU_IMPORT(realtimeNow) realtimeNow();
Ref WEBGPU_IMPORT(encode) encode(Ref);
void WEBGPU_IMPORT(copyBytes) copyBytes(Ref, Ref, double);
Ref WEBGPU_IMPORT(bindCompletion) bindCompletion(Ref, Ref, uint64_t);
void WEBGPU_IMPORT(then) then(Ref, Ref, Ref);
bool WEBGPU_IMPORT(isInstance) isInstance(Ref, Ref);
int32_t WEBGPU_IMPORT(atomicLoad) atomicLoad(Ref, uint32_t);
int32_t WEBGPU_IMPORT(atomicAdd) atomicAdd(Ref, uint32_t, int32_t);
int32_t WEBGPU_IMPORT(atomicSub) atomicSub(Ref, uint32_t, int32_t);
int32_t WEBGPU_IMPORT(atomicStore) atomicStore(Ref, uint32_t, int32_t);
uint32_t WEBGPU_IMPORT(atomicNotify) atomicNotify(Ref, uint32_t);
Ref WEBGPU_IMPORT(createCommandEncoder) createCommandEncoder(Ref, Ref);
Ref WEBGPU_IMPORT(createBuffer) createBuffer(Ref, Ref);
Ref WEBGPU_IMPORT(createSampler) createSampler(Ref, Ref);
Ref WEBGPU_IMPORT(createQuerySet) createQuerySet(Ref, Ref);
Ref WEBGPU_IMPORT(createTexture) createTexture(Ref, Ref);
Ref WEBGPU_IMPORT(createTextureView) createTextureView(Ref, Ref);
void WEBGPU_IMPORT(copyExternalImageToTexture) copyExternalImageToTexture(Ref, Ref, Ref, Ref);
Ref WEBGPU_IMPORT(createComputePipeline) createComputePipeline(Ref, Ref);
Ref WEBGPU_IMPORT(createBindGroup) createBindGroup(Ref, Ref);
Ref WEBGPU_IMPORT(pipelineBindGroupLayout) pipelineBindGroupLayout(Ref, double);
Ref WEBGPU_IMPORT(joinSwizzle) joinSwizzle(Ref, Ref);
void WEBGPU_IMPORT(destroyBuffer) destroyBuffer(Ref);
Ref WEBGPU_IMPORT(mapBufferWhole) mapBufferWhole(Ref, double, double);
Ref WEBGPU_IMPORT(mapBufferSized) mapBufferSized(Ref, double, double, double);
Ref WEBGPU_IMPORT(getMappedRange) getMappedRange(Ref, double, double);
void WEBGPU_IMPORT(unmapBuffer) unmapBuffer(Ref);
void WEBGPU_IMPORT(pushErrorScope) pushErrorScope(Ref, Ref);
Ref WEBGPU_IMPORT(popErrorScope) popErrorScope(Ref);
Ref WEBGPU_IMPORT(getCompilationInfo) getCompilationInfo(Ref);
Ref WEBGPU_IMPORT(onSubmittedWorkDone) onSubmittedWorkDone(Ref);
void WEBGPU_IMPORT(destroyTexture) destroyTexture(Ref);
bool WEBGPU_IMPORT(hasFeature) hasFeature(Ref, Ref);
Ref WEBGPU_IMPORT(beginRenderPass) beginRenderPass(Ref, Ref);
Ref WEBGPU_IMPORT(beginComputePass) beginComputePass(Ref, Ref);
void WEBGPU_IMPORT(resolveQuerySet) resolveQuerySet(Ref, Ref, double, double, Ref, double);
void WEBGPU_IMPORT(writeTimestamp) writeTimestamp(Ref, Ref, double);
void WEBGPU_IMPORT(computeSetPipeline) computeSetPipeline(Ref, Ref);
void WEBGPU_IMPORT(computeSetBindGroup) computeSetBindGroup(Ref, double, Ref, Ref, double, double);
void WEBGPU_IMPORT(dispatchWorkgroups) dispatchWorkgroups(Ref, double, double, double);
void WEBGPU_IMPORT(dispatchWorkgroupsIndirect) dispatchWorkgroupsIndirect(Ref, Ref, double);
void WEBGPU_IMPORT(endComputePass) endComputePass(Ref);
void WEBGPU_IMPORT(clearBufferWhole) clearBufferWhole(Ref, Ref, double);
void WEBGPU_IMPORT(clearBufferSized) clearBufferSized(Ref, Ref, double, double);
void WEBGPU_IMPORT(copyBufferToBuffer) copyBufferToBuffer(Ref, Ref, double, Ref, double, double);
void WEBGPU_IMPORT(copyBufferToTexture) copyBufferToTexture(Ref, Ref, Ref, Ref);
void WEBGPU_IMPORT(copyTextureToBuffer) copyTextureToBuffer(Ref, Ref, Ref, Ref);
void WEBGPU_IMPORT(copyTextureToTexture) copyTextureToTexture(Ref, Ref, Ref, Ref);
void WEBGPU_IMPORT(writeBuffer) writeBuffer(Ref, Ref, double, Ref, double, double);
void WEBGPU_IMPORT(writeTexture) writeTexture(Ref, Ref, Ref, Ref, Ref);
void WEBGPU_IMPORT(setPipeline) setPipeline(Ref, Ref);
void WEBGPU_IMPORT(draw) draw(Ref, double, double, double, double);
void WEBGPU_IMPORT(drawIndexed) drawIndexed(Ref, double, double, double, int32_t, double);
void WEBGPU_IMPORT(drawIndirect) drawIndirect(Ref, Ref, double);
void WEBGPU_IMPORT(drawIndexedIndirect) drawIndexedIndirect(Ref, Ref, double);
void WEBGPU_IMPORT(setBindGroup) setBindGroup(Ref, double, Ref, Ref, double, double);
void WEBGPU_IMPORT(setBlendConstant) setBlendConstant(Ref, Ref);
void WEBGPU_IMPORT(setIndexBufferWhole) setIndexBufferWhole(Ref, Ref, Ref, double);
void WEBGPU_IMPORT(setIndexBufferSized) setIndexBufferSized(Ref, Ref, Ref, double, double);
void WEBGPU_IMPORT(setVertexBufferWhole) setVertexBufferWhole(Ref, double, Ref, double);
void WEBGPU_IMPORT(setVertexBufferSized) setVertexBufferSized(Ref, double, Ref, double, double);
void WEBGPU_IMPORT(setScissorRect) setScissorRect(Ref, double, double, double, double);
void WEBGPU_IMPORT(setViewport) setViewport(Ref, double, double, double, double, double, double);
void WEBGPU_IMPORT(endRenderPass) endRenderPass(Ref);
Ref WEBGPU_IMPORT(finish) finish(Ref);
void WEBGPU_IMPORT(submit) submit(Ref, Ref);
void WEBGPU_IMPORT(destroyQuerySet) destroyQuerySet(Ref);
Ref WEBGPU_IMPORT(computePipelineBindGroupLayout) computePipelineBindGroupLayout(Ref, double);
Ref WEBGPU_IMPORT(createRenderBundleEncoder) createRenderBundleEncoder(Ref, Ref);
Ref WEBGPU_IMPORT(importExternalTexture) importExternalTexture(Ref, Ref);
void WEBGPU_IMPORT(setStencilReference) setStencilReference(Ref, double);
void WEBGPU_IMPORT(beginOcclusionQuery) beginOcclusionQuery(Ref, double);
void WEBGPU_IMPORT(endOcclusionQuery) endOcclusionQuery(Ref);
void WEBGPU_IMPORT(executeBundles) executeBundles(Ref, Ref);
void WEBGPU_IMPORT(pushDebugGroup) pushDebugGroup(Ref, Ref);
void WEBGPU_IMPORT(popDebugGroup) popDebugGroup(Ref);
void WEBGPU_IMPORT(insertDebugMarker) insertDebugMarker(Ref, Ref);
void WEBGPU_IMPORT(computePushDebugGroup) computePushDebugGroup(Ref, Ref);
void WEBGPU_IMPORT(computePopDebugGroup) computePopDebugGroup(Ref);
void WEBGPU_IMPORT(computeInsertDebugMarker) computeInsertDebugMarker(Ref, Ref);
void WEBGPU_IMPORT(encoderPushDebugGroup) encoderPushDebugGroup(Ref, Ref);
void WEBGPU_IMPORT(encoderPopDebugGroup) encoderPopDebugGroup(Ref);
void WEBGPU_IMPORT(encoderInsertDebugMarker) encoderInsertDebugMarker(Ref, Ref);
void WEBGPU_IMPORT(bundleSetPipeline) bundleSetPipeline(Ref, Ref);
void WEBGPU_IMPORT(bundleSetBindGroup) bundleSetBindGroup(Ref, double, Ref, Ref, double, double);
void WEBGPU_IMPORT(bundleSetIndexBufferWhole) bundleSetIndexBufferWhole(Ref, Ref, Ref, double);
void WEBGPU_IMPORT(bundleSetIndexBufferSized) bundleSetIndexBufferSized(Ref, Ref, Ref, double, double);
void WEBGPU_IMPORT(bundleSetVertexBufferWhole) bundleSetVertexBufferWhole(Ref, double, Ref, double);
void WEBGPU_IMPORT(bundleSetVertexBufferSized) bundleSetVertexBufferSized(Ref, double, Ref, double, double);
void WEBGPU_IMPORT(bundleDraw) bundleDraw(Ref, double, double, double, double);
void WEBGPU_IMPORT(bundleDrawIndexed) bundleDrawIndexed(Ref, double, double, double, int32_t, double);
void WEBGPU_IMPORT(bundleDrawIndirect) bundleDrawIndirect(Ref, Ref, double);
void WEBGPU_IMPORT(bundleDrawIndexedIndirect) bundleDrawIndexedIndirect(Ref, Ref, double);
void WEBGPU_IMPORT(bundlePushDebugGroup) bundlePushDebugGroup(Ref, Ref);
void WEBGPU_IMPORT(bundlePopDebugGroup) bundlePopDebugGroup(Ref);
void WEBGPU_IMPORT(bundleInsertDebugMarker) bundleInsertDebugMarker(Ref, Ref);
Ref WEBGPU_IMPORT(bundleFinish) bundleFinish(Ref, Ref);
void WEBGPU_IMPORT(closeExternalSource) closeExternalSource(Ref);
Ref WEBGPU_IMPORT(adapterInfoSnapshot) adapterInfoSnapshot(Ref);
}

// the import is called by bootstrap, before any engine code uses the port.
#define DIRECT_ENUMS(X) \
  X(loadOps, "load op") X(storeOps, "store op") X(indexFormats, "index format") \
  X(textureAspects, "texture aspect") X(textureFormats, "texture format") \
  X(textureDimensions, "texture dimension") X(textureViewDimensions, "texture view dimension") \
  X(swizzles, "component swizzle") X(addressModes, "address mode") X(filterModes, "filter mode") \
  X(mipmapFilterModes, "mipmap filter mode") X(compareFunctions, "compare function") \
  X(queryTypes, "query type") X(featureNames, "feature name") \
  X(primitiveTopologies, "primitive topology") X(frontFaces, "front face") X(cullModes, "cull mode") \
  X(blendOperations, "blend operation") X(blendFactors, "blend factor") \
  X(stencilOperations, "stencil operation") X(vertexFormats, "vertex format") \
  X(vertexStepModes, "vertex step mode") X(bufferBindingTypes, "buffer binding type") \
  X(samplerBindingTypes, "sampler binding type") X(textureSampleTypes, "texture sample type") \
  X(storageTextureAccess, "storage texture access") X(errorFilters, "error filter") \
  X(bufferMapStates, "buffer map state")
#define DIRECT_LIMITS(X) \
  X(maxTextureDimension1D) X(maxTextureDimension2D) X(maxTextureDimension3D) \
  X(maxTextureArrayLayers) X(maxBindGroups) X(maxBindGroupsPlusVertexBuffers) \
  X(maxBindingsPerBindGroup) X(maxDynamicUniformBuffersPerPipelineLayout) \
  X(maxDynamicStorageBuffersPerPipelineLayout) X(maxSampledTexturesPerShaderStage) \
  X(maxSamplersPerShaderStage) X(maxStorageBuffersPerShaderStage) X(maxStorageTexturesPerShaderStage) \
  X(maxUniformBuffersPerShaderStage) X(maxUniformBufferBindingSize) X(maxStorageBufferBindingSize) \
  X(minUniformBufferOffsetAlignment) X(minStorageBufferOffsetAlignment) X(maxVertexBuffers) \
  X(maxBufferSize) X(maxVertexAttributes) X(maxVertexBufferArrayStride) X(maxInterStageShaderVariables) \
  X(maxColorAttachments) X(maxColorAttachmentBytesPerSample) X(maxComputeWorkgroupStorageSize) \
  X(maxComputeInvocationsPerWorkgroup) X(maxComputeWorkgroupSizeX) X(maxComputeWorkgroupSizeY) \
  X(maxComputeWorkgroupSizeZ) X(maxComputeWorkgroupsPerDimension) X(maxImmediateSize)
#define DIRECT_OBJECTS(X) \
  X(missing) X(memory) X(heap) X(byteViewType) X(byteViewArgs) X(commands) \
  X(commandEncoder) X(renderPass) X(colorArrays) \
  X(attachments) X(depthAttachment) X(timestamps) X(clearColors) \
  X(blendColor) X(words) X(wordViewType) \
  X(copySourceTexture) X(copySourceOrigin) X(copyDestinationTexture) X(copyDestinationOrigin) \
  X(copyBuffer) X(copyExtent) X(writeLayout) \
  X(externalImageSource) X(externalImageDest) X(canvasConfig) \
  X(premultipliedAlphaMode) X(srgbColorSpace) \
  X(newBuffer) X(textureDescriptor) X(viewDescriptor) X(viewFormatList) \
  X(samplerDescriptor) X(querySetDescriptor) X(formatIds) X(identitySwizzle) X(swizzleChannels) \
  X(emptyString) X(autoLayout) X(emptyArguments) X(singleArg) X(boolTrue) X(boolFalse) X(objectType) X(arrayType) \
  X(bindGroupDescriptor) X(bindGroupEntries) \
  X(computePass) \
  X(bundleEncoderDescriptor) X(bundleColorFormats) X(bundleDescriptor) X(bundles) \
  X(externalTextureDescriptor) \
  X(resolveFuture) X(rejectFuture) X(validationError) X(memoryError) X(internalError) \
  X(abortErrorName) X(pipelineValidationReason) X(shaderError) X(shaderWarning)
#define DIRECT_KEYS(X) \
  X(label) X(length) X(colorAttachments) X(depthStencilAttachment) X(occlusionQuerySet) \
  X(timestampWrites) X(maxDrawCount) X(view) X(depthSlice) X(resolveTarget) \
  X(clearValue) X(loadOp) X(storeOp) X(r) X(g) X(b) X(a) X(depthClearValue) \
  X(depthLoadOp) X(depthStoreOp) X(depthReadOnly) X(stencilClearValue) X(stencilLoadOp) \
  X(stencilStoreOp) X(stencilReadOnly) X(querySet) X(beginningOfPassWriteIndex) \
  X(endOfPassWriteIndex) X(buffer) X(texture) X(mipLevel) X(origin) X(aspect) \
  X(x) X(y) X(z) X(width) X(height) X(depthOrArrayLayers) X(offset) X(bytesPerRow) X(rowsPerImage) \
  X(size) X(usage) X(mappedAtCreation) X(dimension) X(format) X(mipLevelCount) X(sampleCount) \
  X(viewFormats) X(textureBindingViewDimension) X(baseMipLevel) X(baseArrayLayer) \
  X(arrayLayerCount) X(swizzle) X(queue) X(features) X(limits) X(type) X(count) \
  X(addressModeU) X(addressModeV) X(addressModeW) X(magFilter) X(minFilter) X(mipmapFilter) \
  X(lodMinClamp) X(lodMaxClamp) X(compare) X(maxAnisotropy) \
  X(code) X(layout) X(module) X(entryPoint) X(constants) X(vertex) X(buffers) X(stepMode) \
  X(arrayStride) X(attributes) X(shaderLocation) X(primitive) X(topology) X(stripIndexFormat) \
  X(frontFace) X(cullMode) X(unclippedDepth) X(blend) X(writeMask) X(operation) X(srcFactor) \
  X(dstFactor) X(alpha) X(color) X(fragment) X(targets) X(depthWriteEnabled) X(depthCompare) \
  X(failOp) X(depthFailOp) X(passOp) X(stencilFront) X(stencilBack) X(stencilReadMask) \
  X(stencilWriteMask) X(depthBias) X(depthBiasSlopeScale) X(depthBiasClamp) X(multisample) \
  X(mask) X(alphaToCoverageEnabled) X(compute) X(depthStencil) \
  X(entries) X(binding) X(bindingArraySize) X(resource) X(visibility) X(hasDynamicOffset) X(minBindingSize) \
  X(sampler) X(sampleType) X(viewDimension) X(multisampled) X(access) X(storageTexture) \
  X(externalTexture) X(bindGroupLayouts) X(immediateSize) X(usesResourceTable) \
  X(mapState) X(byteLength) X(name) X(reason) X(message) X(messages) X(lineNum) X(linePos) \
  X(create) X(createShaderModule) X(createRenderPipeline) X(createRenderPipelineAsync) \
  X(createComputePipelineAsync) X(createBindGroupLayout) X(createPipelineLayout) \
  X(source) X(flipY) X(device) X(alphaMode) X(colorSpace) \
  X(colorFormats) X(depthStencilFormat) X(premultipliedAlpha) \
  X(getCurrentTexture) X(configure) X(unconfigure)
#define ENUM(name) name,
#define ENUM_TABLE(name, _) name,
enum class Value : uint32_t { DIRECT_OBJECTS(ENUM) DIRECT_ENUMS(ENUM_TABLE) count };
enum class Key : uint32_t { DIRECT_KEYS(ENUM) };
#undef ENUM_TABLE
#undef ENUM

Ref value(Value key) {
  return __builtin_wasm_table_get(values, uint32_t(key));
}

Ref value(Key key) {
  return __builtin_wasm_table_get(values, uint32_t(Value::count) + uint32_t(key));
}

Ref missing() { return value(Value::missing); }
Ref boolean(bool flag) { return value(flag ? Value::boolTrue : Value::boolFalse); }

// cold pipeline-compilation methods go through the device's own property so
// instance wrappers (pipeline compiler, precompile helpers, corpus rebind) observe them
Ref callMethod(Ref target, Key method, Ref argument) {
  const auto args = value(Value::singleArg);
  setIndex(args, 0, argument);
  const auto result = apply(getValue(target, value(method)), target, args);
  setIndex(args, 0, missing());
  return result;
}

double number(Ref target, Key key) {
  return getNumber(target, value(key));
}

Ref enumValue(Value table, uint32_t code) {
  return getIndex(value(table), code);
}

void set(Ref target, Key key, Ref entry) {
  if (!setValue(target, value(key), entry)) __builtin_trap();
}

void set(Ref target, Key key, double number) {
  if (!setNumber(target, value(key), number)) __builtin_trap();
}

void setOptionalIndex(Ref target, Key key, uint32_t number) {
  if (number == UINT32_MAX) set(target, key, missing());
  else set(target, key, double(number));
}

void setElement(Ref list, uint32_t index, Ref item) {
  if (!setIndex(list, index, item)) __builtin_trap();
}

size_t heapPages;

void refreshHeapViews() {
  const size_t pages = __builtin_wasm_memory_size(0);
  if (heapPages == pages) return;
  const auto args = value(Value::byteViewArgs);
  setElement(args, 0, getValue(value(Value::memory), value(Key::buffer)));
  __builtin_wasm_table_set(values, uint32_t(Value::heap), construct(value(Value::byteViewType), args));
  __builtin_wasm_table_set(values, uint32_t(Value::words), construct(value(Value::wordViewType), args));
  heapPages = pages;
}

Ref heap() {
  refreshHeapViews();
  return value(Value::heap);
}

Ref words() {
  refreshHeapViews();
  return value(Value::words);
}

Ref bytes(const void* start, size_t size) {
  const double address = double(reinterpret_cast<uintptr_t>(start));
  return subarray(heap(), address, address + size);
}

Ref string(WGPUStringView view) {
  if (!view.data) return missing();
  const auto size = view.length == WGPU_STRLEN ? std::strlen(view.data) : view.length;
  // TextDecoder refuses a view of shared memory, so the text is copied out first
  const double address = double(reinterpret_cast<uintptr_t>(view.data));
  return decode(slice(heap(), address, address + size));
}

struct Object {
  uint32_t index, references;
  // never reused, so a descriptor field can tell this object from a later one at the same address
  uint64_t serial;
};
std::vector<uint32_t> freeObjects;
uint64_t lastSerial;

template <class Handle> Handle retain(Ref object) {
  uint32_t index;
  if (freeObjects.empty()) {
    const auto next = __builtin_wasm_table_grow(objects, object, 1);
    if (next < 0) __builtin_trap();
    index = uint32_t(next);
  } else {
    index = freeObjects.back();
    freeObjects.pop_back();
    __builtin_wasm_table_set(objects, index, object);
  }
  return reinterpret_cast<Handle>(new Object{index, 1, ++lastSerial});
}

Ref ref(const void* handle) {
  return handle ? __builtin_wasm_table_get(objects, static_cast<const Object*>(handle)->index)
                : missing();
}

void addRef(void* handle) { ++static_cast<Object*>(handle)->references; }

void release(void* handle) {
  auto* object = static_cast<Object*>(handle);
  if (--object->references) return;
  __builtin_wasm_table_set(objects, object->index, __builtin_wasm_ref_null_extern());
  freeObjects.push_back(object->index);
  delete object;
}

// each hot descriptor object is shared and written only through a Mirror, which
// remembers what every field last received, so an unchanged field costs no import call
constexpr uint64_t missingToken = ~uint64_t(0);

struct Mirror {
  static constexpr uint32_t capacity = 16;
  uint32_t used = 0;
  uint32_t fields[capacity];
  uint64_t tokens[capacity];

  bool unchanged(uint32_t field, uint64_t token) {
    for (uint32_t i = 0; i < used; ++i) {
      if (fields[i] != field) continue;
      if (tokens[i] == token) return true;
      tokens[i] = token;
      return false;
    }
    // a descriptor wider than the mirror writes its remaining fields every time
    if (used == capacity) return false;
    fields[used] = field;
    tokens[used++] = token;
    return false;
  }

  void forget(uint32_t first, uint32_t last) {
    for (uint32_t i = 0; i < used;) {
      if (fields[i] < first || fields[i] > last) {
        ++i;
        continue;
      }
      fields[i] = fields[--used];
      tokens[i] = tokens[used];
    }
  }

  void forget(uint32_t field) { forget(field, field); }
};

uint64_t numberToken(double number) { return __builtin_bit_cast(uint64_t, number); }

uint64_t handleToken(const void* handle) {
  return handle ? static_cast<const Object*>(handle)->serial : missingToken;
}

void put(Ref target, Mirror& mirror, Key key, double number) {
  if (!mirror.unchanged(uint32_t(key), numberToken(number))) set(target, key, number);
}

void putHandle(Ref target, Mirror& mirror, Key key, const void* handle) {
  if (!mirror.unchanged(uint32_t(key), handleToken(handle))) set(target, key, ref(handle));
}

void putEnum(Ref target, Mirror& mirror, Key key, Value table, uint32_t code) {
  if (!mirror.unchanged(uint32_t(key), code)) set(target, key, enumValue(table, code));
}

void putBool(Ref target, Mirror& mirror, Key key, bool flag) {
  if (!mirror.unchanged(uint32_t(key), flag)) set(target, key, boolean(flag));
}

void putMissing(Ref target, Mirror& mirror, Key key) {
  if (!mirror.unchanged(uint32_t(key), missingToken)) set(target, key, missing());
}

void putOptionalIndex(Ref target, Mirror& mirror, Key key, uint32_t number) {
  if (number == UINT32_MAX) putMissing(target, mirror, key);
  else put(target, mirror, key, double(number));
}

// a field that holds one of the fixed descriptor objects, or nothing
void putPresent(Ref target, Mirror& mirror, Key key, bool present, Ref entry) {
  if (mirror.unchanged(uint32_t(key), present ? 1 : missingToken)) return;
  set(target, key, present ? entry : missing());
}

void putLabel(Ref target, Mirror& mirror, Key key, WGPUStringView label) {
  if (!label.data) return putMissing(target, mirror, key);
  mirror.forget(uint32_t(key));
  set(target, key, string(label));
}

void putElement(Ref list, Mirror& mirror, uint32_t index, uint64_t token, Ref item) {
  if (!mirror.unchanged(index, token)) setElement(list, index, item);
}

void putLength(Ref list, Mirror& mirror, uint32_t length) {
  // element indices share the field space; length sits above any index a descriptor uses
  constexpr uint32_t lengthField = UINT32_MAX;
  if (mirror.unchanged(lengthField, length)) return;
  // a shorter list drops its tail, so those elements are unknown again
  mirror.forget(length, lengthField - 1);
  set(list, Key::length, double(length));
}

struct MappedRange {
  size_t offset;
  size_t size;
  void* data;
  void* writableView;
};

struct BufferMapping {
  size_t offset;
  uint64_t end;
  uint64_t future;
  WGPUMapMode mode;
  std::vector<MappedRange> ranges;
};

std::map<WGPUBuffer, BufferMapping> bufferMappings;

void discardMapping(WGPUBuffer buffer, bool write) {
  const auto mapping = bufferMappings.extract(buffer);
  if (mapping.empty()) return;
  for (const auto& range : mapping.mapped().ranges) {
    if (range.writableView) {
      if (write) copyBytes(ref(range.writableView), bytes(range.data, range.size), 0);
      release(range.writableView);
    }
    std::free(range.data);
  }
}

Ref byteView(Ref buffer) {
  const auto args = value(Value::byteViewArgs);
  setElement(args, 0, buffer);
  return construct(value(Value::byteViewType), args);
}

void* mappedRange(WGPUBuffer buffer, size_t offset, size_t size, bool write) {
  const auto mapping = bufferMappings.find(buffer);
  if (mapping == bufferMappings.end() || wgpuBufferGetMapState(buffer) != WGPUBufferMapState_Mapped ||
      (write && mapping->second.mode != WGPUMapMode_Write) ||
      offset % 8 || offset < mapping->second.offset || offset > mapping->second.end) return nullptr;
  const auto remaining = mapping->second.end - offset;
  if (size == WGPU_WHOLE_MAP_SIZE) {
    const auto wholeSize = wgpuBufferGetSize(buffer) - offset;
    if (wholeSize > SIZE_MAX) return nullptr;
    size = size_t(wholeSize);
  }
  if (size % 4 || size > remaining) return nullptr;
  for (const auto& range : mapping->second.ranges) {
    if (uint64_t(offset) < uint64_t(range.offset) + range.size &&
        uint64_t(range.offset) < uint64_t(offset) + size) return nullptr;
  }
  auto* data = std::malloc(size ? size : 1);
  if (!data) return nullptr;
  const auto view = byteView(getMappedRange(ref(buffer), double(offset), double(size)));
  // only mappedAtCreation starts with guaranteed zeroes.
  if (mapping->second.future == 0) std::memset(data, 0, size);
  else copyBytes(heap(), view, double(reinterpret_cast<uintptr_t>(data)));
  mapping->second.ranges.push_back({offset, size, data, write ? retain<void*>(view) : nullptr});
  return data;
}

using Callback = std::variant<WGPUBufferMapCallbackInfo, WGPUQueueWorkDoneCallbackInfo,
    WGPUCreateRenderPipelineAsyncCallbackInfo, WGPUCreateComputePipelineAsyncCallbackInfo,
    WGPUPopErrorScopeCallbackInfo, WGPUCompilationInfoCallbackInfo>;

struct Future {
  Callback callback;
  WGPUBuffer buffer;
  void* result = nullptr;
  bool rejected = false;

  WGPUCallbackMode mode() const {
    return std::visit([](const auto& info) { return info.mode; }, callback);
  }
};

uint64_t lastFuture;
uint64_t lastSubmission;
std::map<uint64_t, Future> futures;

WGPUFuture watch(Ref promise, Callback callback, WGPUBuffer buffer = nullptr) {
  const auto id = ++lastFuture;
  futures.emplace(id, Future{callback, buffer});
  if (buffer) addRef(buffer);
  then(promise, bindCompletion(value(Value::resolveFuture), missing(), id),
      bindCompletion(value(Value::rejectFuture), missing(), id));
  return {id};
}

std::string utf8(Ref text) {
  const auto result = encode(text);
  std::string bytes(size_t(number(result, Key::byteLength)), '\0');
  copyBytes(heap(), result, double(reinterpret_cast<uintptr_t>(bytes.data())));
  return bytes;
}

void compilationInfo(const WGPUCompilationInfoCallbackInfo& callback, Ref result) {
  const auto messages = getValue(result, value(Key::messages));
  const auto count = uint32_t(number(messages, Key::length));
  std::vector<WGPUCompilationMessage> entries(count);
  std::vector<WGPUDawnCompilationMessageUtf16> positions(count);
  std::vector<std::string> texts(count);
  for (uint32_t index = 0; index < count; ++index) {
    const auto message = getIndex(messages, index);
    auto& entry = entries[index];
    auto& position = positions[index];
    auto& text = texts[index];
    text = utf8(getValue(message, value(Key::message)));
    entry = WGPU_COMPILATION_MESSAGE_INIT;
    position = WGPU_DAWN_COMPILATION_MESSAGE_UTF16_INIT;
    entry.nextInChain = &position.chain;
    entry.message = {text.data(), text.size()};
    const auto type = getValue(message, value(Key::type));
    entry.type = sameValue(type, value(Value::shaderError)) ? WGPUCompilationMessageType_Error
        : sameValue(type, value(Value::shaderWarning)) ? WGPUCompilationMessageType_Warning
        : WGPUCompilationMessageType_Info;
    entry.lineNum = uint64_t(number(message, Key::lineNum));
    entry.linePos = position.linePos = uint64_t(number(message, Key::linePos));
    entry.offset = position.offset = uint64_t(number(message, Key::offset));
    entry.length = position.length = uint64_t(number(message, Key::length));
  }
  const WGPUCompilationInfo info{nullptr, count, entries.data()};
  callback.callback(WGPUCompilationInfoRequestStatus_Success, &info, callback.userdata1,
      callback.userdata2);
}

void dispatchFuture(uint64_t id) {
  const auto focus = futures.extract(id);
  const auto& future = focus.mapped();
  const auto result = ref(future.result);
  const auto rejected = future.rejected;
  std::string storage;
  WGPUStringView message{nullptr, WGPU_STRLEN};
  if (rejected) {
    storage = utf8(getValue(result, value(Key::message)));
    message = {storage.data(), storage.size()};
  }
  if (const auto* callback = std::get_if<WGPUBufferMapCallbackInfo>(&future.callback)) {
    auto status = WGPUMapAsyncStatus_Success;
    if (rejected) {
      status = sameValue(getValue(result, value(Key::name)), value(Value::abortErrorName))
          ? WGPUMapAsyncStatus_Aborted : WGPUMapAsyncStatus_Error;
    }
    if (callback->callback)
      callback->callback(status, message, callback->userdata1, callback->userdata2);
  } else if (const auto* callback = std::get_if<WGPUQueueWorkDoneCallbackInfo>(&future.callback)) {
    auto status = rejected ? WGPUQueueWorkDoneStatus_Error : WGPUQueueWorkDoneStatus_Success;
    if (callback->callback)
      callback->callback(status, message, callback->userdata1, callback->userdata2);
  } else if (const auto* callback = std::get_if<WGPUCreateRenderPipelineAsyncCallbackInfo>(&future.callback)) {
    auto status = WGPUCreatePipelineAsyncStatus_Success;
    if (rejected) {
      status = sameValue(getValue(result, value(Key::reason)), value(Value::pipelineValidationReason))
          ? WGPUCreatePipelineAsyncStatus_ValidationError : WGPUCreatePipelineAsyncStatus_InternalError;
    }
    if (callback->callback) {
      auto pipeline = rejected ? nullptr : retain<WGPURenderPipeline>(result);
      callback->callback(status, pipeline, message, callback->userdata1, callback->userdata2);
    }
  } else if (const auto* callback = std::get_if<WGPUCreateComputePipelineAsyncCallbackInfo>(&future.callback)) {
    auto status = WGPUCreatePipelineAsyncStatus_Success;
    if (rejected) {
      status = sameValue(getValue(result, value(Key::reason)), value(Value::pipelineValidationReason))
          ? WGPUCreatePipelineAsyncStatus_ValidationError : WGPUCreatePipelineAsyncStatus_InternalError;
    }
    if (callback->callback) {
      auto pipeline = rejected ? nullptr : retain<WGPUComputePipeline>(result);
      callback->callback(status, pipeline, message, callback->userdata1, callback->userdata2);
    }
  } else if (const auto* callback = std::get_if<WGPUPopErrorScopeCallbackInfo>(&future.callback)) {
    auto type = rejected ? WGPUErrorType_Unknown : WGPUErrorType_NoError;
    if (!rejected && !sameValue(result, __builtin_wasm_ref_null_extern())) {
      if (isInstance(value(Value::validationError), result)) type = WGPUErrorType_Validation;
      else if (isInstance(value(Value::memoryError), result)) type = WGPUErrorType_OutOfMemory;
      else if (isInstance(value(Value::internalError), result)) type = WGPUErrorType_Internal;
      else type = WGPUErrorType_Unknown;
      storage = utf8(getValue(result, value(Key::message)));
      message = {storage.data(), storage.size()};
    }
    if (callback->callback)
      callback->callback(WGPUPopErrorScopeStatus_Success, type, message, callback->userdata1,
          callback->userdata2);
  } else if (const auto* callback = std::get_if<WGPUCompilationInfoCallbackInfo>(&future.callback)) {
    if (rejected) __builtin_trap();
    if (callback->callback) compilationInfo(*callback, result);
  }
  if (future.buffer) wgpuBufferRelease(future.buffer);
  release(future.result);
}

void completeFuture(uint64_t id, Ref result, bool rejected) {
  const auto found = futures.find(id);
  if (found == futures.end()) __builtin_trap();
  auto& future = found->second;
  if (rejected && future.buffer) {
    const auto map = bufferMappings.find(future.buffer);
    if (map != bufferMappings.end() && map->second.future == id) discardMapping(future.buffer, false);
  }
  future.result = retain<void*>(result);
  future.rejected = rejected;
  if (future.mode() == WGPUCallbackMode_AllowSpontaneous) dispatchFuture(id);
}

// the fixed descriptor objects bootstrap hands out, each held as a handle so reaching one is a table read
constexpr uint32_t maxColorAttachments = 8;
void* attachmentEntries[maxColorAttachments];
void* clearColorEntries[maxColorAttachments];
void* colorLists[maxColorAttachments + 1];
Mirror attachmentMirrors[maxColorAttachments];
Mirror clearColorMirrors[maxColorAttachments];
Mirror colorListMirrors[maxColorAttachments + 1];
Mirror renderPassMirror, depthMirror, timestampMirror, blendColorMirror;
Mirror copyBufferMirror, extentMirror, writeLayoutMirror;
Mirror externalSourceMirror, externalDestinationMirror;

struct CopyTexture {
  Value entry, origin;
  Mirror entryMirror, originMirror;
};
CopyTexture copySource{Value::copySourceTexture, Value::copySourceOrigin};
CopyTexture copyDestination{Value::copyDestinationTexture, Value::copyDestinationOrigin};

void putOperations(Ref target, Mirror& mirror, Key loadKey, Key storeKey, WGPULoadOp load,
    WGPUStoreOp store) {
  putEnum(target, mirror, loadKey, Value::loadOps, load);
  putEnum(target, mirror, storeKey, Value::storeOps, store);
}

void putColor(Ref target, Mirror& mirror, const WGPUColor& color) {
  put(target, mirror, Key::r, color.r);
  put(target, mirror, Key::g, color.g);
  put(target, mirror, Key::b, color.b);
  put(target, mirror, Key::a, color.a);
}

// browsers read dynamic offsets straight from a Uint32Array range, so the heap is passed as is
double wordIndex(const uint32_t* offsets) {
  return double(reinterpret_cast<uintptr_t>(offsets) / sizeof(uint32_t));
}

Ref textureCopy(CopyTexture& copy, const WGPUTexelCopyTextureInfo& source) {
  const auto entry = value(copy.entry);
  const auto origin = value(copy.origin);
  put(origin, copy.originMirror, Key::x, double(source.origin.x));
  put(origin, copy.originMirror, Key::y, double(source.origin.y));
  put(origin, copy.originMirror, Key::z, double(source.origin.z));
  putHandle(entry, copy.entryMirror, Key::texture, source.texture);
  put(entry, copy.entryMirror, Key::mipLevel, double(source.mipLevel));
  putPresent(entry, copy.entryMirror, Key::origin, true, origin);
  putEnum(entry, copy.entryMirror, Key::aspect, Value::textureAspects, source.aspect);
  return entry;
}

void copyLayout(Ref entry, Mirror& mirror, const WGPUTexelCopyBufferLayout& layout) {
  put(entry, mirror, Key::offset, double(layout.offset));
  putOptionalIndex(entry, mirror, Key::bytesPerRow, layout.bytesPerRow);
  putOptionalIndex(entry, mirror, Key::rowsPerImage, layout.rowsPerImage);
}

Ref bufferCopy(const WGPUTexelCopyBufferInfo& source) {
  const auto entry = value(Value::copyBuffer);
  copyLayout(entry, copyBufferMirror, source.layout);
  putHandle(entry, copyBufferMirror, Key::buffer, source.buffer);
  return entry;
}

Ref copyExtent(const WGPUExtent3D& source) {
  const auto entry = value(Value::copyExtent);
  put(entry, extentMirror, Key::width, double(source.width));
  put(entry, extentMirror, Key::height, double(source.height));
  put(entry, extentMirror, Key::depthOrArrayLayers, double(source.depthOrArrayLayers));
  return entry;
}

Ref colorAttachments(const WGPURenderPassDescriptor& descriptor) {
  const auto count = descriptor.colorAttachmentCount;
  if (count > maxColorAttachments) __builtin_trap();
  const auto list = ref(colorLists[count]);
  auto& listMirror = colorListMirrors[count];
  for (uint32_t index = 0; index < count; ++index) {
    const auto& source = descriptor.colorAttachments[index];
    if (source.nextInChain) __builtin_trap();
    if (!source.view) {
      putElement(list, listMirror, index, missingToken, missing());
      continue;
    }
    const auto entry = ref(attachmentEntries[index]);
    auto& mirror = attachmentMirrors[index];
    putHandle(entry, mirror, Key::view, source.view);
    putOptionalIndex(entry, mirror, Key::depthSlice, source.depthSlice);
    putHandle(entry, mirror, Key::resolveTarget, source.resolveTarget);
    putColor(ref(clearColorEntries[index]), clearColorMirrors[index], source.clearValue);
    putOperations(entry, mirror, Key::loadOp, Key::storeOp, source.loadOp, source.storeOp);
    putElement(list, listMirror, index, 1, entry);
  }
  return list;
}

bool depthStencil(const WGPURenderPassDepthStencilAttachment* source) {
  if (!source) return false;
  if (source->nextInChain) __builtin_trap();
  const auto entry = value(Value::depthAttachment);
  auto& mirror = depthMirror;
  putHandle(entry, mirror, Key::view, source->view);
  if (source->depthLoadOp == WGPULoadOp_Clear)
    put(entry, mirror, Key::depthClearValue, double(source->depthClearValue));
  else putMissing(entry, mirror, Key::depthClearValue);
  putBool(entry, mirror, Key::depthReadOnly, source->depthReadOnly);
  put(entry, mirror, Key::stencilClearValue, double(source->stencilClearValue));
  putBool(entry, mirror, Key::stencilReadOnly, source->stencilReadOnly);
  putOperations(entry, mirror, Key::depthLoadOp, Key::depthStoreOp, source->depthLoadOp,
      source->depthStoreOp);
  putOperations(entry, mirror, Key::stencilLoadOp, Key::stencilStoreOp, source->stencilLoadOp,
      source->stencilStoreOp);
  return true;
}

bool timestamps(const WGPUPassTimestampWrites* source) {
  if (!source) return false;
  if (source->nextInChain) __builtin_trap();
  const auto entry = value(Value::timestamps);
  auto& mirror = timestampMirror;
  putHandle(entry, mirror, Key::querySet, source->querySet);
  putOptionalIndex(entry, mirror, Key::beginningOfPassWriteIndex, source->beginningOfPassWriteIndex);
  putOptionalIndex(entry, mirror, Key::endOfPassWriteIndex, source->endOfPassWriteIndex);
  return true;
}

Ref viewSwizzle(const WGPUChainedStruct* chain) {
  if (!chain) return missing();
  if (chain->sType != WGPUSType_TextureComponentSwizzleDescriptor || chain->next)
    __builtin_trap();
  const auto& swizzle = reinterpret_cast<const WGPUTextureComponentSwizzleDescriptor*>(chain)->swizzle;
  const auto identity = value(Value::identitySwizzle);
  const auto channels = value(Value::swizzleChannels);
  const WGPUComponentSwizzle values[] = {swizzle.r, swizzle.g, swizzle.b, swizzle.a};
  for (uint32_t index = 0; index < 4; ++index)
    setElement(channels, index, values[index] == WGPUComponentSwizzle_Undefined
        ? getIndex(identity, index) : enumValue(Value::swizzles, values[index]));
  return joinSwizzle(channels, value(Value::emptyString));
}

Ref newObject() {
  return construct(value(Value::objectType), value(Value::emptyArguments));
}

Ref newArray() {
  return construct(value(Value::arrayType), value(Value::emptyArguments));
}

// bind group descriptors reuse one entry object per position, each with its mirror
struct PooledEntry {
  void* handle;
  Mirror mirror;
};
std::vector<PooledEntry> bindGroupEntryPool, bufferResourcePool;
Mirror bindGroupMirror, bindGroupEntriesMirror;

PooledEntry& pooled(std::vector<PooledEntry>& pool, uint32_t index) {
  while (pool.size() <= index)
    pool.push_back({retain<void*>(construct(value(Value::objectType), value(Value::emptyArguments))), {}});
  return pool[index];
}

void putResource(Ref binding, Mirror& mirror, const WGPUBindGroupEntry& source, uint32_t index) {
  if (const auto* chain = source.nextInChain) {
    if (chain->sType != WGPUSType_ExternalTextureBindingEntry || chain->next) __builtin_trap();
    return putHandle(binding, mirror, Key::resource,
        reinterpret_cast<const WGPUExternalTextureBindingEntry*>(chain)->externalTexture);
  }
  if (!source.buffer) {
    return putHandle(binding, mirror, Key::resource,
        source.sampler ? static_cast<const void*>(source.sampler) : source.textureView);
  }
  auto& buffer = pooled(bufferResourcePool, index);
  const auto resource = ref(buffer.handle);
  putHandle(resource, buffer.mirror, Key::buffer, source.buffer);
  put(resource, buffer.mirror, Key::offset, double(source.offset));
  if (source.size == WGPU_WHOLE_SIZE) putMissing(resource, buffer.mirror, Key::size);
  else put(resource, buffer.mirror, Key::size, double(source.size));
  // the pooled buffer resource is the one object this position ever holds besides handles
  constexpr uint64_t pooledBufferToken = missingToken - 1;
  if (!mirror.unchanged(uint32_t(Key::resource), pooledBufferToken)) set(binding, Key::resource, resource);
}

// cold pipeline/layout/shader descriptors allocate fresh objects so async device
// hooks (such as deferred precompile helpers) observe an immutable descriptor
Ref bindGroupLayoutEntry(const WGPUBindGroupLayoutEntry& source) {
  const auto entry = newObject();
  set(entry, Key::binding, double(source.binding));
  if (source.bindingArraySize) set(entry, Key::bindingArraySize, double(source.bindingArraySize));
  set(entry, Key::visibility, double(source.visibility));
  auto buffer = missing();
  if (source.buffer.type != WGPUBufferBindingType_BindingNotUsed) {
    buffer = newObject();
    set(buffer, Key::type, enumValue(Value::bufferBindingTypes, source.buffer.type));
    set(buffer, Key::hasDynamicOffset, boolean(source.buffer.hasDynamicOffset));
    set(buffer, Key::minBindingSize, double(source.buffer.minBindingSize));
  }
  set(entry, Key::buffer, buffer);
  auto sampler = missing();
  if (source.sampler.type != WGPUSamplerBindingType_BindingNotUsed) {
    sampler = newObject();
    set(sampler, Key::type, enumValue(Value::samplerBindingTypes, source.sampler.type));
  }
  set(entry, Key::sampler, sampler);
  auto texture = missing();
  if (source.texture.sampleType != WGPUTextureSampleType_BindingNotUsed) {
    texture = newObject();
    set(texture, Key::sampleType, enumValue(Value::textureSampleTypes, source.texture.sampleType));
    set(texture, Key::viewDimension, enumValue(Value::textureViewDimensions, source.texture.viewDimension));
    set(texture, Key::multisampled, boolean(source.texture.multisampled));
  }
  set(entry, Key::texture, texture);
  auto storageTexture = missing();
  if (source.storageTexture.access != WGPUStorageTextureAccess_BindingNotUsed) {
    storageTexture = newObject();
    set(storageTexture, Key::access, enumValue(Value::storageTextureAccess, source.storageTexture.access));
    set(storageTexture, Key::format, enumValue(Value::textureFormats, source.storageTexture.format));
    set(storageTexture, Key::viewDimension,
        enumValue(Value::textureViewDimensions, source.storageTexture.viewDimension));
  }
  set(entry, Key::storageTexture, storageTexture);
  auto externalTexture = missing();
  if (const auto* chain = source.nextInChain) {
    if (chain->sType != WGPUSType_ExternalTextureBindingLayout || chain->next) __builtin_trap();
    externalTexture = newObject();
  }
  set(entry, Key::externalTexture, externalTexture);
  return entry;
}

Ref pipelineConstants(const WGPUConstantEntry* source, size_t count) {
  if (!count) return missing();
  // every override name must reach WebGPU validation, including __proto__.
  const auto object = callMethod(value(Value::objectType), Key::create, __builtin_wasm_ref_null_extern());
  for (uint32_t index = 0; index < count; ++index) {
    if (source[index].nextInChain) __builtin_trap();
    if (!setNumber(object, string(source[index].key), source[index].value)) __builtin_trap();
  }
  return object;
}

template <class State>
void programmableStage(Ref entry, const State& source) {
  if (source.nextInChain) __builtin_trap();
  set(entry, Key::module, ref(source.module));
  set(entry, Key::entryPoint, string(source.entryPoint));
  set(entry, Key::constants, pipelineConstants(source.constants, source.constantCount));
}

Ref primitiveState(const WGPUPrimitiveState& source) {
  if (source.nextInChain) __builtin_trap();
  const auto entry = newObject();
  set(entry, Key::topology, enumValue(Value::primitiveTopologies, source.topology));
  set(entry, Key::stripIndexFormat, enumValue(Value::indexFormats, source.stripIndexFormat));
  set(entry, Key::frontFace, enumValue(Value::frontFaces, source.frontFace));
  set(entry, Key::cullMode, enumValue(Value::cullModes, source.cullMode));
  set(entry, Key::unclippedDepth, boolean(source.unclippedDepth));
  return entry;
}

Ref stencilFace(const WGPUStencilFaceState& source) {
  const auto entry = newObject();
  set(entry, Key::compare, enumValue(Value::compareFunctions, source.compare));
  set(entry, Key::failOp, enumValue(Value::stencilOperations, source.failOp));
  set(entry, Key::depthFailOp, enumValue(Value::stencilOperations, source.depthFailOp));
  set(entry, Key::passOp, enumValue(Value::stencilOperations, source.passOp));
  return entry;
}

Ref depthState(const WGPUDepthStencilState* source) {
  if (!source) return missing();
  if (source->nextInChain) __builtin_trap();
  const auto entry = newObject();
  set(entry, Key::format, enumValue(Value::textureFormats, source->format));
  if (source->depthWriteEnabled == WGPUOptionalBool_Undefined)
    set(entry, Key::depthWriteEnabled, missing());
  else
    set(entry, Key::depthWriteEnabled, boolean(source->depthWriteEnabled == WGPUOptionalBool_True));
  set(entry, Key::depthCompare, enumValue(Value::compareFunctions, source->depthCompare));
  set(entry, Key::stencilFront, stencilFace(source->stencilFront));
  set(entry, Key::stencilBack, stencilFace(source->stencilBack));
  set(entry, Key::stencilReadMask, double(source->stencilReadMask));
  set(entry, Key::stencilWriteMask, double(source->stencilWriteMask));
  set(entry, Key::depthBias, double(source->depthBias));
  set(entry, Key::depthBiasSlopeScale, double(source->depthBiasSlopeScale));
  set(entry, Key::depthBiasClamp, double(source->depthBiasClamp));
  return entry;
}

Ref multisampleState(const WGPUMultisampleState& source) {
  if (source.nextInChain) __builtin_trap();
  const auto entry = newObject();
  set(entry, Key::count, double(source.count));
  set(entry, Key::mask, double(source.mask));
  set(entry, Key::alphaToCoverageEnabled, boolean(source.alphaToCoverageEnabled));
  return entry;
}

Ref vertexState(const WGPUVertexState& source) {
  const auto entry = newObject();
  programmableStage(entry, source);
  auto buffers = missing();
  if (source.bufferCount) {
    buffers = newArray();
    set(buffers, Key::length, double(source.bufferCount));
    for (uint32_t index = 0; index < source.bufferCount; ++index) {
      const auto& layout = source.buffers[index];
      if (layout.nextInChain) __builtin_trap();
      if (layout.stepMode == WGPUVertexStepMode_Undefined && !layout.attributeCount) {
        setElement(buffers, index, __builtin_wasm_ref_null_extern());
        continue;
      }
      const auto buffer = newObject();
      const auto attributes = newArray();
      set(attributes, Key::length, double(layout.attributeCount));
      for (uint32_t attribute = 0; attribute < layout.attributeCount; ++attribute) {
        const auto& item = layout.attributes[attribute];
        if (item.nextInChain) __builtin_trap();
        const auto output = newObject();
        set(output, Key::format, enumValue(Value::vertexFormats, item.format));
        set(output, Key::offset, double(item.offset));
        set(output, Key::shaderLocation, double(item.shaderLocation));
        setElement(attributes, attribute, output);
      }
      set(buffer, Key::arrayStride, double(layout.arrayStride));
      set(buffer, Key::stepMode, enumValue(Value::vertexStepModes, layout.stepMode));
      set(buffer, Key::attributes, attributes);
      setElement(buffers, index, buffer);
    }
  }
  set(entry, Key::buffers, buffers);
  return entry;
}

Ref blendComponent(const WGPUBlendComponent& source) {
  const auto entry = newObject();
  set(entry, Key::operation, enumValue(Value::blendOperations, source.operation));
  set(entry, Key::srcFactor, enumValue(Value::blendFactors, source.srcFactor));
  set(entry, Key::dstFactor, enumValue(Value::blendFactors, source.dstFactor));
  return entry;
}

Ref colorBlend(const WGPUBlendState* source) {
  if (!source) return missing();
  const auto entry = newObject();
  set(entry, Key::color, blendComponent(source->color));
  set(entry, Key::alpha, blendComponent(source->alpha));
  return entry;
}

Ref fragmentState(const WGPUFragmentState* source) {
  if (!source) return missing();
  const auto entry = newObject();
  programmableStage(entry, *source);
  const auto targets = newArray();
  set(targets, Key::length, double(source->targetCount));
  for (uint32_t index = 0; index < source->targetCount; ++index) {
    const auto& target = source->targets[index];
    if (target.nextInChain) __builtin_trap();
    if (target.format == WGPUTextureFormat_Undefined) {
      setElement(targets, index, missing());
      continue;
    }
    const auto output = newObject();
    set(output, Key::format, enumValue(Value::textureFormats, target.format));
    set(output, Key::blend, colorBlend(target.blend));
    set(output, Key::writeMask, double(target.writeMask));
    setElement(targets, index, output);
  }
  set(entry, Key::targets, targets);
  return entry;
}

Ref pipelineLayout(WGPUPipelineLayout layout) {
  return layout ? ref(layout) : value(Value::autoLayout);
}

Ref renderPipeline(const WGPURenderPipelineDescriptor& source) {
  if (source.nextInChain) __builtin_trap();
  const auto entry = newObject();
  set(entry, Key::label, string(source.label));
  set(entry, Key::layout, pipelineLayout(source.layout));
  set(entry, Key::vertex, vertexState(source.vertex));
  set(entry, Key::primitive, primitiveState(source.primitive));
  set(entry, Key::depthStencil, depthState(source.depthStencil));
  set(entry, Key::multisample, multisampleState(source.multisample));
  set(entry, Key::fragment, fragmentState(source.fragment));
  return entry;
}
}  // namespace

extern "C" void peach_webgpu_bootstrap() {
  // perf: iterate packed names to shrink the WebGPU startup code in world.wasm.
#define NAME(name) #name "\0"
#define TABLE(name, key) key "\0"
  static constexpr char names[] = DIRECT_OBJECTS(NAME) DIRECT_ENUMS(TABLE) DIRECT_KEYS(NAME);
#undef TABLE
#undef NAME
  uint32_t index = 0;
  for (const char* key = names; *key; ++index) {
    const size_t length = std::strlen(key);
    const bool object = index < uint32_t(Value::count);
    if (__builtin_wasm_table_grow(values, bootstrapValue(key, length, object), 1) != int(index))
      __builtin_trap();
    key += length + 1;
  }
  heapPages = __builtin_wasm_memory_size(0);
  for (uint32_t index = 0; index < maxColorAttachments; ++index) {
    attachmentEntries[index] = retain<void*>(getIndex(value(Value::attachments), index));
    clearColorEntries[index] = retain<void*>(getIndex(value(Value::clearColors), index));
  }
  for (uint32_t count = 0; count <= maxColorAttachments; ++count)
    colorLists[count] = retain<void*>(getIndex(value(Value::colorArrays), count));
}

extern "C" void* peach_webgpu_import(Ref object) { return retain<void*>(object); }
extern "C" Ref peach_webgpu_ref(const void* handle) { return ref(handle); }
extern "C" void peach_webgpu_release(void* handle) { release(handle); }

extern "C" WGPUTexture peach_webgpu_canvas_texture(const void* context) {
  const auto target = ref(context);
  return retain<WGPUTexture>(
      apply(getValue(target, value(Key::getCurrentTexture)), target, value(Value::emptyArguments)));
}

void copyExternalImage(WGPUQueue queue, const void* source, uint32_t srcX, uint32_t srcY,
    int flipY, WGPUTexture destination, uint32_t mipLevel, uint32_t dstX, uint32_t dstY,
    uint32_t dstZ, uint32_t aspect, bool premultipliedAlpha, bool displayP3,
    uint32_t width, uint32_t height, uint32_t depth) {
  const auto src = value(Value::externalImageSource);
  const auto srcOrigin = value(copySource.origin);
  put(srcOrigin, copySource.originMirror, Key::x, double(srcX));
  put(srcOrigin, copySource.originMirror, Key::y, double(srcY));
  putHandle(src, externalSourceMirror, Key::source, source);
  putPresent(src, externalSourceMirror, Key::origin, true, srcOrigin);
  putBool(src, externalSourceMirror, Key::flipY, flipY != 0);

  const auto dst = value(Value::externalImageDest);
  const auto dstOrigin = value(copyDestination.origin);
  put(dstOrigin, copyDestination.originMirror, Key::x, double(dstX));
  put(dstOrigin, copyDestination.originMirror, Key::y, double(dstY));
  put(dstOrigin, copyDestination.originMirror, Key::z, double(dstZ));
  putHandle(dst, externalDestinationMirror, Key::texture, destination);
  put(dst, externalDestinationMirror, Key::mipLevel, double(mipLevel));
  putPresent(dst, externalDestinationMirror, Key::origin, true, dstOrigin);
  putEnum(dst, externalDestinationMirror, Key::aspect, Value::textureAspects, aspect);
  putBool(dst, externalDestinationMirror, Key::premultipliedAlpha, premultipliedAlpha);
  if (!externalDestinationMirror.unchanged(uint32_t(Key::colorSpace), displayP3))
    set(dst, Key::colorSpace, displayP3 ? string({"display-p3", WGPU_STRLEN}) : value(Value::srgbColorSpace));

  copyExternalImageToTexture(ref(queue), src, dst, copyExtent({width, height, depth}));
  putHandle(src, externalSourceMirror, Key::source, nullptr);
  putHandle(dst, externalDestinationMirror, Key::texture, nullptr);
}

extern "C" void peach_webgpu_copy_external_image(
    WGPUQueue queue, const void* source, uint32_t srcX, uint32_t srcY, int flipY,
    WGPUTexture destination, uint32_t dstX, uint32_t dstY, uint32_t width, uint32_t height) {
  copyExternalImage(queue, source, srcX, srcY, flipY, destination, 0, dstX, dstY, 0,
      uint32_t(WGPUTextureAspect_All), false, false, width, height, 1);
}

extern "C" void peach_webgpu_configure_canvas(
    const void* context, WGPUDevice device, WGPUTextureFormat format, WGPUTextureUsage usage) {
  const auto config = value(Value::canvasConfig);
  set(config, Key::device, ref(device));
  set(config, Key::format, enumValue(Value::textureFormats, uint32_t(format)));
  set(config, Key::usage, double(usage));
  set(config, Key::alphaMode, value(Value::premultipliedAlphaMode));
  set(config, Key::colorSpace, value(Value::srgbColorSpace));
  callMethod(ref(context), Key::configure, config);
  set(config, Key::device, missing());
}

extern "C" void peach_webgpu_unconfigure_canvas(const void* context) {
  const auto target = ref(context);
  apply(getValue(target, value(Key::unconfigure)), target, value(Value::emptyArguments));
}

extern "C" void peach_webgpu_set_label(const void* handle, const char* data, size_t length) {
  if (!handle) return;
  set(ref(handle), Key::label, string({data, length}));
}

extern "C" void peach_webgpu_atomic_add_notify(
    const void* arrayHandle, uint32_t index, int32_t delta) {
  if (!arrayHandle) return;
  const auto arr = ref(arrayHandle);
  atomicAdd(arr, index, delta);
  atomicNotify(arr, index);
}

extern "C" void peach_webgpu_copy_external_image_ex(
    WGPUQueue queue, const void* source, uint32_t srcX, uint32_t srcY, int flipY,
    WGPUTexture destination, uint32_t mipLevel, uint32_t dstX, uint32_t dstY, uint32_t dstZ,
    uint32_t aspect, int premultipliedAlpha, int displayP3,
    uint32_t width, uint32_t height, uint32_t depth) {
  copyExternalImage(queue, source, srcX, srcY, flipY, destination, mipLevel, dstX, dstY, dstZ,
      aspect, premultipliedAlpha != 0, displayP3 != 0, width, height, depth);
}

extern "C" void peach_webgpu_close_external(const void* handle) {
  if (handle) closeExternalSource(ref(handle));
}

extern "C" WGPUExternalTexture peach_webgpu_import_external_texture(
    WGPUDevice device, const void* source, WGPUStringView label) {
  const auto entry = value(Value::externalTextureDescriptor);
  set(entry, Key::label, string(label));
  set(entry, Key::source, ref(source));
  const auto result = retain<WGPUExternalTexture>(importExternalTexture(ref(device), entry));
  set(entry, Key::source, missing());
  return result;
}

extern "C" size_t peach_webgpu_adapter_snapshot_json(WGPUDevice device, char* out, size_t capacity) {
  if (!device) return 0;
  const std::string json = utf8(adapterInfoSnapshot(ref(device)));
  if (out && capacity > 0) {
    const size_t n = std::min(json.size(), capacity - 1);
    std::memcpy(out, json.data(), n);
    out[n] = '\0';
  }
  return json.size();
}

extern "C" double __wrap_emscripten_get_now() { return monotonicNow(); }

extern "C" __wasi_errno_t __wrap___wasi_clock_time_get(__wasi_clockid_t clock,
    __wasi_timestamp_t, __wasi_timestamp_t* time) {
  if (clock > __WASI_CLOCKID_THREAD_CPUTIME_ID) return __WASI_ERRNO_INVAL;
  const double milliseconds = clock == __WASI_CLOCKID_REALTIME ? realtimeNow() : monotonicNow();
  *time = __wasi_timestamp_t(std::round(milliseconds * 1'000'000));
  return __WASI_ERRNO_SUCCESS;
}

extern "C" void peach_webgpu_resolve_future(uint64_t id, Ref result) {
  completeFuture(id, result, false);
}

extern "C" void peach_webgpu_reject_future(uint64_t id, Ref error) {
  completeFuture(id, error, true);
}

extern "C" WGPUWaitStatus wgpuInstanceWaitAny(
    WGPUInstance, size_t count, WGPUFutureWaitInfo* infos, uint64_t timeout) {
  if (timeout) return WGPUWaitStatus_Error;
  if (count == 0) return WGPUWaitStatus_Success;
  std::vector<uint64_t> ready;
  bool completed = false;
  for (size_t index = 0; index < count; ++index) {
    const auto id = infos[index].future.id;
    if (id == 0 || id > lastFuture) return WGPUWaitStatus_Error;
    const auto found = futures.find(id);
    infos[index].completed = found == futures.end() || found->second.result;
    completed |= infos[index].completed;
    if (found != futures.end() && found->second.result) ready.push_back(id);
  }
  std::sort(ready.begin(), ready.end());
  for (auto id : ready)
    if (futures.contains(id)) dispatchFuture(id);
  return completed ? WGPUWaitStatus_Success : WGPUWaitStatus_TimedOut;
}

extern "C" void wgpuInstanceProcessEvents(WGPUInstance) {
  std::vector<uint64_t> ready;
  for (const auto& [id, future] : futures)
    if (future.result && future.mode() == WGPUCallbackMode_AllowProcessEvents) ready.push_back(id);
  for (auto id : ready)
    if (futures.contains(id)) dispatchFuture(id);
}

extern "C" WGPUQueue wgpuDeviceGetQueue(WGPUDevice device) {
  return retain<WGPUQueue>(getValue(ref(device), value(Key::queue)));
}

extern "C" WGPUBool wgpuDeviceHasFeature(WGPUDevice device, WGPUFeatureName feature) {
  return hasFeature(getValue(ref(device), value(Key::features)),
      enumValue(Value::featureNames, feature));
}

extern "C" WGPUStatus wgpuDeviceGetLimits(WGPUDevice device, WGPULimits* output) {
  if (output->nextInChain) __builtin_trap();
  const auto limits = getValue(ref(device), value(Key::limits));
// perf: named here, not cached at boot, so a module that never asks for limits carries none of them.
#define READ_LIMIT(name) \
  { \
    const double limit = getNumber(limits, string({#name, sizeof(#name) - 1})); \
    output->name = std::isfinite(limit) ? static_cast<decltype(output->name)>(limit) : 0; \
  }
  DIRECT_LIMITS(READ_LIMIT)
#undef READ_LIMIT
  return WGPUStatus_Success;
}

extern "C" WGPUBuffer wgpuDeviceCreateBuffer(WGPUDevice device, const WGPUBufferDescriptor* descriptor) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = value(Value::newBuffer);
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::size, double(descriptor->size));
  set(entry, Key::usage, double(descriptor->usage));
  set(entry, Key::mappedAtCreation, boolean(descriptor->mappedAtCreation));
  const auto buffer = retain<WGPUBuffer>(createBuffer(ref(device), entry));
  if (descriptor->mappedAtCreation && wgpuBufferGetMapState(buffer) == WGPUBufferMapState_Mapped)
    bufferMappings.emplace(buffer, BufferMapping{0, descriptor->size, 0, WGPUMapMode_Write, {}});
  return buffer;
}

extern "C" void wgpuBufferDestroy(WGPUBuffer buffer) {
  discardMapping(buffer, false);
  destroyBuffer(ref(buffer));
}

extern "C" void wgpuBufferRelease(WGPUBuffer buffer) {
  if (reinterpret_cast<Object*>(buffer)->references == 1) discardMapping(buffer, false);
  release(buffer);
}

extern "C" WGPUBufferMapState wgpuBufferGetMapState(WGPUBuffer buffer) {
  const auto state = getValue(ref(buffer), value(Key::mapState));
  if (sameValue(state, enumValue(Value::bufferMapStates, WGPUBufferMapState_Mapped)))
    return WGPUBufferMapState_Mapped;
  if (sameValue(state, enumValue(Value::bufferMapStates, WGPUBufferMapState_Pending)))
    return WGPUBufferMapState_Pending;
  return WGPUBufferMapState_Unmapped;
}

extern "C" WGPUFuture wgpuBufferMapAsync(WGPUBuffer buffer, WGPUMapMode mode,
    size_t offset, size_t size, WGPUBufferMapCallbackInfo callback) {
  const auto previous = wgpuBufferGetMapState(buffer);
  const auto promise = size == WGPU_WHOLE_MAP_SIZE ? mapBufferWhole(ref(buffer), double(mode), double(offset))
      : mapBufferSized(ref(buffer), double(mode), double(offset), double(size));
  const auto future = watch(promise, callback, buffer);
  if (previous == WGPUBufferMapState_Unmapped && wgpuBufferGetMapState(buffer) == WGPUBufferMapState_Pending) {
    const uint64_t end = size == WGPU_WHOLE_MAP_SIZE ? wgpuBufferGetSize(buffer) : uint64_t(offset) + size;
    bufferMappings.emplace(buffer, BufferMapping{offset, end, future.id, mode, {}});
  }
  return future;
}

extern "C" void* wgpuBufferGetMappedRange(WGPUBuffer buffer, size_t offset, size_t size) {
  return mappedRange(buffer, offset, size, true);
}

extern "C" const void* wgpuBufferGetConstMappedRange(WGPUBuffer buffer, size_t offset, size_t size) {
  return mappedRange(buffer, offset, size, false);
}

extern "C" void wgpuBufferUnmap(WGPUBuffer buffer) {
  discardMapping(buffer, true);
  unmapBuffer(ref(buffer));
}

extern "C" uint64_t wgpuBufferGetSize(WGPUBuffer buffer) { return uint64_t(number(ref(buffer), Key::size)); }
extern "C" WGPUBufferUsage wgpuBufferGetUsage(WGPUBuffer buffer) {
  return WGPUBufferUsage(number(ref(buffer), Key::usage));
}
extern "C" void wgpuBufferSetLabel(WGPUBuffer buffer, WGPUStringView label) {
  set(ref(buffer), Key::label, string(label));
}

extern "C" WGPUSampler wgpuDeviceCreateSampler(WGPUDevice device, const WGPUSamplerDescriptor* descriptor) {
  auto entry = missing();
  if (descriptor) {
    if (descriptor->nextInChain) __builtin_trap();
    entry = value(Value::samplerDescriptor);
    set(entry, Key::label, string(descriptor->label));
    set(entry, Key::addressModeU, enumValue(Value::addressModes, descriptor->addressModeU));
    set(entry, Key::addressModeV, enumValue(Value::addressModes, descriptor->addressModeV));
    set(entry, Key::addressModeW, enumValue(Value::addressModes, descriptor->addressModeW));
    set(entry, Key::minFilter, enumValue(Value::filterModes, descriptor->minFilter));
    set(entry, Key::magFilter, enumValue(Value::filterModes, descriptor->magFilter));
    set(entry, Key::mipmapFilter, enumValue(Value::mipmapFilterModes, descriptor->mipmapFilter));
    set(entry, Key::lodMinClamp, double(descriptor->lodMinClamp));
    set(entry, Key::lodMaxClamp, double(descriptor->lodMaxClamp));
    set(entry, Key::compare, enumValue(Value::compareFunctions, descriptor->compare));
    set(entry, Key::maxAnisotropy, double(descriptor->maxAnisotropy));
  }
  return retain<WGPUSampler>(createSampler(ref(device), entry));
}

extern "C" WGPUQuerySet wgpuDeviceCreateQuerySet(WGPUDevice device, const WGPUQuerySetDescriptor* descriptor) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = value(Value::querySetDescriptor);
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::type, enumValue(Value::queryTypes, descriptor->type));
  set(entry, Key::count, double(descriptor->count));
  return retain<WGPUQuerySet>(createQuerySet(ref(device), entry));
}

extern "C" WGPUTexture wgpuDeviceCreateTexture(WGPUDevice device, const WGPUTextureDescriptor* descriptor) {
  const auto entry = value(Value::textureDescriptor);
  const auto viewFormats = value(Value::viewFormatList);
  set(viewFormats, Key::length, double(descriptor->viewFormatCount));
  for (uint32_t index = 0; index < descriptor->viewFormatCount; ++index)
    setElement(viewFormats, index, enumValue(Value::textureFormats, descriptor->viewFormats[index]));
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::size, copyExtent(descriptor->size));
  set(entry, Key::usage, double(descriptor->usage));
  set(entry, Key::dimension, enumValue(Value::textureDimensions, descriptor->dimension));
  set(entry, Key::format, enumValue(Value::textureFormats, descriptor->format));
  set(entry, Key::mipLevelCount, double(descriptor->mipLevelCount));
  set(entry, Key::sampleCount, double(descriptor->sampleCount));
  set(entry, Key::viewFormats, viewFormats);
  auto binding = missing();
  if (const auto* chain = descriptor->nextInChain) {
    if (chain->sType != WGPUSType_TextureBindingViewDimension || chain->next) __builtin_trap();
    const auto* extension = reinterpret_cast<const WGPUTextureBindingViewDimension*>(chain);
    binding = enumValue(Value::textureViewDimensions, extension->textureBindingViewDimension);
  }
  set(entry, Key::textureBindingViewDimension, binding);
  return retain<WGPUTexture>(createTexture(ref(device), entry));
}

extern "C" WGPUTextureView wgpuTextureCreateView(WGPUTexture texture, const WGPUTextureViewDescriptor* descriptor) {
  auto entry = missing();
  if (descriptor) {
    entry = value(Value::viewDescriptor);
    set(entry, Key::label, string(descriptor->label));
    set(entry, Key::format, enumValue(Value::textureFormats, descriptor->format));
    set(entry, Key::dimension, enumValue(Value::textureViewDimensions, descriptor->dimension));
    set(entry, Key::usage, double(descriptor->usage));
    set(entry, Key::baseMipLevel, double(descriptor->baseMipLevel));
    set(entry, Key::baseArrayLayer, double(descriptor->baseArrayLayer));
    setOptionalIndex(entry, Key::mipLevelCount, descriptor->mipLevelCount);
    setOptionalIndex(entry, Key::arrayLayerCount, descriptor->arrayLayerCount);
    set(entry, Key::aspect, enumValue(Value::textureAspects, descriptor->aspect));
    set(entry, Key::swizzle, viewSwizzle(descriptor->nextInChain));
  }
  return retain<WGPUTextureView>(createTextureView(ref(texture), entry));
}

extern "C" WGPUTextureFormat wgpuTextureGetFormat(WGPUTexture texture) {
  const auto format = getValue(ref(texture), value(Key::format));
  const double index = getNumber(value(Value::formatIds), format);
  return std::isfinite(index) ? WGPUTextureFormat(index) : WGPUTextureFormat_Undefined;
}

#define TEXTURE_PROPERTY(exportName, property, result) \
  extern "C" result wgpuTextureGet##exportName(WGPUTexture texture) { \
    return result(number(ref(texture), Key::property)); \
  }
TEXTURE_PROPERTY(Width, width, uint32_t)
TEXTURE_PROPERTY(Height, height, uint32_t)
TEXTURE_PROPERTY(DepthOrArrayLayers, depthOrArrayLayers, uint32_t)
TEXTURE_PROPERTY(MipLevelCount, mipLevelCount, uint32_t)
TEXTURE_PROPERTY(SampleCount, sampleCount, uint32_t)
TEXTURE_PROPERTY(Usage, usage, WGPUTextureUsage)
#undef TEXTURE_PROPERTY

extern "C" void wgpuTextureDestroy(WGPUTexture texture) { destroyTexture(ref(texture)); }
extern "C" void wgpuTextureSetLabel(WGPUTexture texture, WGPUStringView label) {
  set(ref(texture), Key::label, string(label));
}
extern "C" void wgpuTextureViewSetLabel(WGPUTextureView view, WGPUStringView label) {
  set(ref(view), Key::label, string(label));
}

extern "C" WGPUCommandEncoder wgpuDeviceCreateCommandEncoder(
    WGPUDevice device, const WGPUCommandEncoderDescriptor* descriptor) {
  auto entry = missing();
  if (descriptor) {
    if (descriptor->nextInChain) __builtin_trap();
    entry = value(Value::commandEncoder);
    set(entry, Key::label, string(descriptor->label));
  }
  return retain<WGPUCommandEncoder>(createCommandEncoder(ref(device), entry));
}

extern "C" WGPUShaderModule wgpuDeviceCreateShaderModule(
    WGPUDevice device, const WGPUShaderModuleDescriptor* descriptor) {
  const auto* chain = descriptor->nextInChain;
  if (!chain || chain->sType != WGPUSType_ShaderSourceWGSL || chain->next) __builtin_trap();
  const auto& source = *reinterpret_cast<const WGPUShaderSourceWGSL*>(chain);
  const auto entry = newObject();
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::code, string(source.code));
  return retain<WGPUShaderModule>(callMethod(ref(device), Key::createShaderModule, entry));
}

extern "C" WGPURenderPipeline wgpuDeviceCreateRenderPipeline(
    WGPUDevice device, const WGPURenderPipelineDescriptor* descriptor) {
  return retain<WGPURenderPipeline>(
      callMethod(ref(device), Key::createRenderPipeline, renderPipeline(*descriptor)));
}

extern "C" WGPUFuture wgpuDeviceCreateRenderPipelineAsync(WGPUDevice device,
    const WGPURenderPipelineDescriptor* descriptor, WGPUCreateRenderPipelineAsyncCallbackInfo callback) {
  return watch(
      callMethod(ref(device), Key::createRenderPipelineAsync, renderPipeline(*descriptor)),
      callback);
}

extern "C" void wgpuDevicePushErrorScope(WGPUDevice device, WGPUErrorFilter filter) {
  pushErrorScope(ref(device), enumValue(Value::errorFilters, filter));
}

extern "C" WGPUFuture wgpuDevicePopErrorScope(WGPUDevice device, WGPUPopErrorScopeCallbackInfo callback) {
  return watch(popErrorScope(ref(device)), callback);
}

extern "C" WGPUFuture wgpuShaderModuleGetCompilationInfo(
    WGPUShaderModule shader, WGPUCompilationInfoCallbackInfo callback) {
  return watch(getCompilationInfo(ref(shader)), callback);
}

extern "C" WGPUComputePipeline wgpuDeviceCreateComputePipeline(
    WGPUDevice device, const WGPUComputePipelineDescriptor* descriptor) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = newObject();
  const auto compute = newObject();
  programmableStage(compute, descriptor->compute);
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::layout, pipelineLayout(descriptor->layout));
  set(entry, Key::compute, compute);
  return retain<WGPUComputePipeline>(createComputePipeline(ref(device), entry));
}

extern "C" WGPUFuture wgpuDeviceCreateComputePipelineAsync(
    WGPUDevice device, const WGPUComputePipelineDescriptor* descriptor,
    WGPUCreateComputePipelineAsyncCallbackInfo callback) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = newObject();
  const auto compute = newObject();
  programmableStage(compute, descriptor->compute);
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::layout, pipelineLayout(descriptor->layout));
  set(entry, Key::compute, compute);
  return watch(callMethod(ref(device), Key::createComputePipelineAsync, entry), callback);
}

extern "C" WGPUBindGroupLayout wgpuComputePipelineGetBindGroupLayout(
    WGPUComputePipeline pipeline, uint32_t index) {
  return retain<WGPUBindGroupLayout>(
      computePipelineBindGroupLayout(ref(pipeline), double(index)));
}

extern "C" void wgpuQuerySetDestroy(WGPUQuerySet querySet) {
  destroyQuerySet(ref(querySet));
}

extern "C" WGPURenderBundleEncoder wgpuDeviceCreateRenderBundleEncoder(
    WGPUDevice device, const WGPURenderBundleEncoderDescriptor* descriptor) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = value(Value::bundleEncoderDescriptor);
  const auto formats = value(Value::bundleColorFormats);
  set(formats, Key::length, double(descriptor->colorFormatCount));
  for (uint32_t i = 0; i < descriptor->colorFormatCount; ++i) {
    setElement(formats, i,
        descriptor->colorFormats[i] == WGPUTextureFormat_Undefined
            ? __builtin_wasm_ref_null_extern()
            : enumValue(Value::textureFormats, descriptor->colorFormats[i]));
  }
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::colorFormats, formats);
  set(entry, Key::depthStencilFormat,
      descriptor->depthStencilFormat == WGPUTextureFormat_Undefined
          ? missing()
          : enumValue(Value::textureFormats, descriptor->depthStencilFormat));
  set(entry, Key::sampleCount, double(descriptor->sampleCount ? descriptor->sampleCount : 1));
  set(entry, Key::depthReadOnly, boolean(descriptor->depthReadOnly));
  set(entry, Key::stencilReadOnly, boolean(descriptor->stencilReadOnly));
  return retain<WGPURenderBundleEncoder>(createRenderBundleEncoder(ref(device), entry));
}

extern "C" WGPUBindGroupLayout wgpuRenderPipelineGetBindGroupLayout(
    WGPURenderPipeline pipeline, uint32_t index) {
  return retain<WGPUBindGroupLayout>(pipelineBindGroupLayout(ref(pipeline), double(index)));
}

extern "C" WGPUBindGroup wgpuDeviceCreateBindGroup(
    WGPUDevice device, const WGPUBindGroupDescriptor* descriptor) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = value(Value::bindGroupDescriptor);
  const auto entries = value(Value::bindGroupEntries);
  putLength(entries, bindGroupEntriesMirror, uint32_t(descriptor->entryCount));
  for (uint32_t index = 0; index < descriptor->entryCount; ++index) {
    const auto& source = descriptor->entries[index];
    auto& binding = pooled(bindGroupEntryPool, index);
    const auto target = ref(binding.handle);
    put(target, binding.mirror, Key::binding, double(source.binding));
    putResource(target, binding.mirror, source, index);
    putElement(entries, bindGroupEntriesMirror, index, 1, target);
  }
  putLabel(entry, bindGroupMirror, Key::label, descriptor->label);
  putHandle(entry, bindGroupMirror, Key::layout, descriptor->layout);
  putPresent(entry, bindGroupMirror, Key::entries, true, entries);
  return retain<WGPUBindGroup>(createBindGroup(ref(device), entry));
}

extern "C" WGPUBindGroupLayout wgpuDeviceCreateBindGroupLayout(
    WGPUDevice device, const WGPUBindGroupLayoutDescriptor* descriptor) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = newObject();
  const auto entries = newArray();
  set(entries, Key::length, double(descriptor->entryCount));
  for (uint32_t index = 0; index < descriptor->entryCount; ++index)
    setElement(entries, index, bindGroupLayoutEntry(descriptor->entries[index]));
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::entries, entries);
  return retain<WGPUBindGroupLayout>(
      callMethod(ref(device), Key::createBindGroupLayout, entry));
}

// the browser validates usesResourceTable, which the pinned C descriptor lacks.
extern "C" WGPUPipelineLayout peach_webgpu_create_pipeline_layout(
    WGPUDevice device, const WGPUPipelineLayoutDescriptor* descriptor, bool usesResourceTable) {
  if (descriptor->nextInChain) __builtin_trap();
  const auto entry = newObject();
  const auto groups = newArray();
  set(groups, Key::length, double(descriptor->bindGroupLayoutCount));
  for (uint32_t index = 0; index < descriptor->bindGroupLayoutCount; ++index)
    setElement(groups, index, ref(descriptor->bindGroupLayouts[index]));
  set(entry, Key::label, string(descriptor->label));
  set(entry, Key::bindGroupLayouts, groups);
  set(entry, Key::immediateSize, double(descriptor->immediateSize));
  if (usesResourceTable) set(entry, Key::usesResourceTable, boolean(true));
  return retain<WGPUPipelineLayout>(
      callMethod(ref(device), Key::createPipelineLayout, entry));
}

extern "C" WGPUPipelineLayout wgpuDeviceCreatePipelineLayout(
    WGPUDevice device, const WGPUPipelineLayoutDescriptor* descriptor) {
  return peach_webgpu_create_pipeline_layout(device, descriptor, false);
}

extern "C" WGPURenderPassEncoder wgpuCommandEncoderBeginRenderPass(
    WGPUCommandEncoder encoder, const WGPURenderPassDescriptor* descriptor) {
  const auto entry = value(Value::renderPass);
  auto& mirror = renderPassMirror;
  putLabel(entry, mirror, Key::label, descriptor->label);
  const auto colors = colorAttachments(*descriptor);
  if (!mirror.unchanged(uint32_t(Key::colorAttachments), descriptor->colorAttachmentCount))
    set(entry, Key::colorAttachments, colors);
  putPresent(entry, mirror, Key::depthStencilAttachment,
      depthStencil(descriptor->depthStencilAttachment), value(Value::depthAttachment));
  putHandle(entry, mirror, Key::occlusionQuerySet, descriptor->occlusionQuerySet);
  putPresent(entry, mirror, Key::timestampWrites, timestamps(descriptor->timestampWrites),
      value(Value::timestamps));
  if (const auto* chain = descriptor->nextInChain) {
    if (chain->sType != WGPUSType_RenderPassMaxDrawCount || chain->next) __builtin_trap();
    const auto* draws = reinterpret_cast<const WGPURenderPassMaxDrawCount*>(chain);
    put(entry, mirror, Key::maxDrawCount, double(draws->maxDrawCount));
  } else {
    putMissing(entry, mirror, Key::maxDrawCount);
  }
  return retain<WGPURenderPassEncoder>(beginRenderPass(ref(encoder), entry));
}

extern "C" WGPUComputePassEncoder wgpuCommandEncoderBeginComputePass(
    WGPUCommandEncoder encoder, const WGPUComputePassDescriptor* descriptor) {
  auto entry = missing();
  if (descriptor) {
    if (descriptor->nextInChain) __builtin_trap();
    entry = value(Value::computePass);
    set(entry, Key::label, string(descriptor->label));
    set(entry, Key::timestampWrites,
        timestamps(descriptor->timestampWrites) ? value(Value::timestamps) : missing());
  }
  return retain<WGPUComputePassEncoder>(beginComputePass(ref(encoder), entry));
}

extern "C" void wgpuComputePassEncoderSetPipeline(
    WGPUComputePassEncoder pass, WGPUComputePipeline pipeline) {
  computeSetPipeline(ref(pass), ref(pipeline));
}

extern "C" void wgpuComputePassEncoderSetBindGroup(WGPUComputePassEncoder pass,
    uint32_t index, WGPUBindGroup group, size_t count, const uint32_t* offsets) {
  computeSetBindGroup(ref(pass), double(index), ref(group), words(), wordIndex(offsets), double(count));
}

extern "C" void wgpuComputePassEncoderDispatchWorkgroups(
    WGPUComputePassEncoder pass, uint32_t x, uint32_t y, uint32_t z) {
  dispatchWorkgroups(ref(pass), double(x), double(y), double(z));
}

extern "C" void wgpuComputePassEncoderDispatchWorkgroupsIndirect(
    WGPUComputePassEncoder pass, WGPUBuffer buffer, uint64_t offset) {
  dispatchWorkgroupsIndirect(ref(pass), ref(buffer), double(offset));
}

extern "C" void wgpuComputePassEncoderEnd(WGPUComputePassEncoder pass) {
  endComputePass(ref(pass));
}

extern "C" void wgpuCommandEncoderResolveQuerySet(WGPUCommandEncoder encoder,
    WGPUQuerySet queries, uint32_t first, uint32_t count, WGPUBuffer destination, uint64_t offset) {
  resolveQuerySet(ref(encoder), ref(queries), double(first), double(count),
      ref(destination), double(offset));
}

extern "C" void wgpuCommandEncoderWriteTimestamp(
    WGPUCommandEncoder encoder, WGPUQuerySet queries, uint32_t index) {
  writeTimestamp(ref(encoder), ref(queries), double(index));
}

extern "C" void wgpuCommandEncoderClearBuffer(WGPUCommandEncoder encoder,
    WGPUBuffer buffer, uint64_t offset, uint64_t size) {
  if (size == WGPU_WHOLE_SIZE) clearBufferWhole(ref(encoder), ref(buffer), double(offset));
  else clearBufferSized(ref(encoder), ref(buffer), double(offset), double(size));
}

extern "C" void wgpuCommandEncoderCopyBufferToBuffer(WGPUCommandEncoder encoder,
    WGPUBuffer source, uint64_t sourceOffset, WGPUBuffer destination, uint64_t destinationOffset,
    uint64_t size) {
  copyBufferToBuffer(ref(encoder), ref(source), double(sourceOffset),
      ref(destination), double(destinationOffset), double(size));
}

extern "C" void wgpuCommandEncoderCopyBufferToTexture(WGPUCommandEncoder encoder,
    const WGPUTexelCopyBufferInfo* source, const WGPUTexelCopyTextureInfo* destination,
    const WGPUExtent3D* extent) {
  copyBufferToTexture(ref(encoder), bufferCopy(*source),
      textureCopy(copyDestination, *destination),
      copyExtent(*extent));
}

extern "C" void wgpuCommandEncoderCopyTextureToBuffer(WGPUCommandEncoder encoder,
    const WGPUTexelCopyTextureInfo* source, const WGPUTexelCopyBufferInfo* destination,
    const WGPUExtent3D* extent) {
  copyTextureToBuffer(ref(encoder),
      textureCopy(copySource, *source),
      bufferCopy(*destination), copyExtent(*extent));
}

extern "C" void wgpuCommandEncoderCopyTextureToTexture(WGPUCommandEncoder encoder,
    const WGPUTexelCopyTextureInfo* source, const WGPUTexelCopyTextureInfo* destination,
    const WGPUExtent3D* extent) {
  copyTextureToTexture(ref(encoder),
      textureCopy(copySource, *source),
      textureCopy(copyDestination, *destination),
      copyExtent(*extent));
}

extern "C" void wgpuRenderPassEncoderSetPipeline(WGPURenderPassEncoder pass,
    WGPURenderPipeline pipeline) {
  setPipeline(ref(pass), ref(pipeline));
}

extern "C" void wgpuRenderPassEncoderDraw(WGPURenderPassEncoder pass, uint32_t vertices,
    uint32_t instances, uint32_t firstVertex, uint32_t firstInstance) {
  draw(ref(pass), vertices, instances, firstVertex, firstInstance);
}

extern "C" void wgpuRenderPassEncoderDrawIndexed(WGPURenderPassEncoder pass, uint32_t indices,
    uint32_t instances, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance) {
  drawIndexed(ref(pass), indices, instances, firstIndex, baseVertex, firstInstance);
}

extern "C" void wgpuRenderPassEncoderDrawIndirect(WGPURenderPassEncoder pass,
    WGPUBuffer buffer, uint64_t offset) {
  drawIndirect(ref(pass), ref(buffer), double(offset));
}

extern "C" void wgpuRenderPassEncoderDrawIndexedIndirect(WGPURenderPassEncoder pass,
    WGPUBuffer buffer, uint64_t offset) {
  drawIndexedIndirect(ref(pass), ref(buffer), double(offset));
}

extern "C" void wgpuRenderPassEncoderSetBindGroup(WGPURenderPassEncoder pass, uint32_t index,
    WGPUBindGroup group, size_t count, const uint32_t* offsets) {
  setBindGroup(ref(pass), double(index), ref(group), words(), wordIndex(offsets), double(count));
}

extern "C" void wgpuRenderPassEncoderSetBlendConstant(WGPURenderPassEncoder pass,
    const WGPUColor* color) {
  const auto entry = value(Value::blendColor);
  putColor(entry, blendColorMirror, *color);
  setBlendConstant(ref(pass), entry);
}

extern "C" void wgpuRenderPassEncoderSetIndexBuffer(WGPURenderPassEncoder pass, WGPUBuffer buffer,
    WGPUIndexFormat format, uint64_t offset, uint64_t size) {
  const auto kind = getIndex(value(Value::indexFormats), format);
  if (size == WGPU_WHOLE_SIZE) setIndexBufferWhole(ref(pass), ref(buffer), kind, double(offset));
  else setIndexBufferSized(ref(pass), ref(buffer), kind, double(offset), double(size));
}

extern "C" void wgpuRenderPassEncoderSetVertexBuffer(WGPURenderPassEncoder pass, uint32_t slot,
    WGPUBuffer buffer, uint64_t offset, uint64_t size) {
  // WebIDL's vertex-buffer argument is nullable; a null C handle unbinds it.
  const auto bound = buffer ? ref(buffer) : __builtin_wasm_ref_null_extern();
  if (size == WGPU_WHOLE_SIZE) setVertexBufferWhole(ref(pass), double(slot), bound, double(offset));
  else setVertexBufferSized(ref(pass), double(slot), bound, double(offset), double(size));
}

extern "C" void wgpuRenderPassEncoderSetScissorRect(WGPURenderPassEncoder pass,
    uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
  setScissorRect(ref(pass), x, y, width, height);
}

extern "C" void wgpuRenderPassEncoderSetViewport(WGPURenderPassEncoder pass,
    float x, float y, float width, float height, float minimumDepth, float maximumDepth) {
  setViewport(ref(pass), x, y, width, height, minimumDepth, maximumDepth);
}

extern "C" void wgpuRenderPassEncoderSetStencilReference(
    WGPURenderPassEncoder pass, uint32_t reference) {
  setStencilReference(ref(pass), double(reference));
}

extern "C" void wgpuRenderPassEncoderBeginOcclusionQuery(
    WGPURenderPassEncoder pass, uint32_t queryIndex) {
  beginOcclusionQuery(ref(pass), double(queryIndex));
}

extern "C" void wgpuRenderPassEncoderEndOcclusionQuery(WGPURenderPassEncoder pass) {
  endOcclusionQuery(ref(pass));
}

extern "C" void wgpuRenderPassEncoderExecuteBundles(
    WGPURenderPassEncoder pass, size_t count, const WGPURenderBundle* bundles) {
  const auto list = value(Value::bundles);
  for (uint32_t i = 0; i < count; ++i) setElement(list, i, ref(bundles[i]));
  set(list, Key::length, double(count));
  executeBundles(ref(pass), list);
  set(list, Key::length, 0.0);
}

extern "C" void wgpuRenderPassEncoderPushDebugGroup(
    WGPURenderPassEncoder pass, WGPUStringView label) {
  pushDebugGroup(ref(pass), string(label));
}

extern "C" void wgpuRenderPassEncoderPopDebugGroup(WGPURenderPassEncoder pass) {
  popDebugGroup(ref(pass));
}

extern "C" void wgpuRenderPassEncoderInsertDebugMarker(
    WGPURenderPassEncoder pass, WGPUStringView label) {
  insertDebugMarker(ref(pass), string(label));
}

extern "C" void wgpuComputePassEncoderPushDebugGroup(
    WGPUComputePassEncoder pass, WGPUStringView label) {
  computePushDebugGroup(ref(pass), string(label));
}

extern "C" void wgpuComputePassEncoderPopDebugGroup(WGPUComputePassEncoder pass) {
  computePopDebugGroup(ref(pass));
}

extern "C" void wgpuComputePassEncoderInsertDebugMarker(
    WGPUComputePassEncoder pass, WGPUStringView label) {
  computeInsertDebugMarker(ref(pass), string(label));
}

extern "C" void wgpuCommandEncoderPushDebugGroup(
    WGPUCommandEncoder encoder, WGPUStringView label) {
  encoderPushDebugGroup(ref(encoder), string(label));
}

extern "C" void wgpuCommandEncoderPopDebugGroup(WGPUCommandEncoder encoder) {
  encoderPopDebugGroup(ref(encoder));
}

extern "C" void wgpuCommandEncoderInsertDebugMarker(
    WGPUCommandEncoder encoder, WGPUStringView label) {
  encoderInsertDebugMarker(ref(encoder), string(label));
}

extern "C" void wgpuRenderBundleEncoderSetPipeline(
    WGPURenderBundleEncoder encoder, WGPURenderPipeline pipeline) {
  bundleSetPipeline(ref(encoder), ref(pipeline));
}

extern "C" void wgpuRenderBundleEncoderSetBindGroup(WGPURenderBundleEncoder encoder,
    uint32_t index, WGPUBindGroup group, size_t count, const uint32_t* offsets) {
  bundleSetBindGroup(ref(encoder), double(index), ref(group), words(), wordIndex(offsets), double(count));
}

extern "C" void wgpuRenderBundleEncoderSetIndexBuffer(WGPURenderBundleEncoder encoder,
    WGPUBuffer buffer, WGPUIndexFormat format, uint64_t offset, uint64_t size) {
  const auto kind = getIndex(value(Value::indexFormats), format);
  if (size == WGPU_WHOLE_SIZE) bundleSetIndexBufferWhole(ref(encoder), ref(buffer), kind, double(offset));
  else bundleSetIndexBufferSized(ref(encoder), ref(buffer), kind, double(offset), double(size));
}

extern "C" void wgpuRenderBundleEncoderSetVertexBuffer(WGPURenderBundleEncoder encoder,
    uint32_t slot, WGPUBuffer buffer, uint64_t offset, uint64_t size) {
  const auto bound = buffer ? ref(buffer) : __builtin_wasm_ref_null_extern();
  if (size == WGPU_WHOLE_SIZE) bundleSetVertexBufferWhole(ref(encoder), double(slot), bound, double(offset));
  else bundleSetVertexBufferSized(ref(encoder), double(slot), bound, double(offset), double(size));
}

extern "C" void wgpuRenderBundleEncoderDraw(WGPURenderBundleEncoder encoder, uint32_t vertices,
    uint32_t instances, uint32_t firstVertex, uint32_t firstInstance) {
  bundleDraw(ref(encoder), vertices, instances, firstVertex, firstInstance);
}

extern "C" void wgpuRenderBundleEncoderDrawIndexed(WGPURenderBundleEncoder encoder,
    uint32_t indices, uint32_t instances, uint32_t firstIndex, int32_t baseVertex,
    uint32_t firstInstance) {
  bundleDrawIndexed(ref(encoder), indices, instances, firstIndex, baseVertex, firstInstance);
}

extern "C" void wgpuRenderBundleEncoderDrawIndirect(WGPURenderBundleEncoder encoder,
    WGPUBuffer buffer, uint64_t offset) {
  bundleDrawIndirect(ref(encoder), ref(buffer), double(offset));
}

extern "C" void wgpuRenderBundleEncoderDrawIndexedIndirect(WGPURenderBundleEncoder encoder,
    WGPUBuffer buffer, uint64_t offset) {
  bundleDrawIndexedIndirect(ref(encoder), ref(buffer), double(offset));
}

extern "C" void wgpuRenderBundleEncoderPushDebugGroup(
    WGPURenderBundleEncoder encoder, WGPUStringView label) {
  bundlePushDebugGroup(ref(encoder), string(label));
}

extern "C" void wgpuRenderBundleEncoderPopDebugGroup(WGPURenderBundleEncoder encoder) {
  bundlePopDebugGroup(ref(encoder));
}

extern "C" void wgpuRenderBundleEncoderInsertDebugMarker(
    WGPURenderBundleEncoder encoder, WGPUStringView label) {
  bundleInsertDebugMarker(ref(encoder), string(label));
}

extern "C" WGPURenderBundle wgpuRenderBundleEncoderFinish(
    WGPURenderBundleEncoder encoder, const WGPURenderBundleDescriptor* descriptor) {
  auto entry = missing();
  if (descriptor && descriptor->label.data) {
    entry = value(Value::bundleDescriptor);
    set(entry, Key::label, string(descriptor->label));
  }
  return retain<WGPURenderBundle>(bundleFinish(ref(encoder), entry));
}

extern "C" void wgpuRenderPassEncoderEnd(WGPURenderPassEncoder pass) { endRenderPass(ref(pass)); }

extern "C" WGPUCommandBuffer wgpuCommandEncoderFinish(WGPUCommandEncoder encoder,
    const WGPUCommandBufferDescriptor*) {
  return retain<WGPUCommandBuffer>(finish(ref(encoder)));
}

extern "C" uint64_t peach_webgpu_submission_serial() {
  return lastSubmission;
}

extern "C" void wgpuQueueSubmit(WGPUQueue queue, size_t count, const WGPUCommandBuffer* commands) {
  const auto list = value(Value::commands);
  for (uint32_t index = 0; index < count; ++index) setElement(list, index, ref(commands[index]));
  submit(ref(queue), list);
  if (count) ++lastSubmission;
  set(list, Key::length, 0.0);
}

extern "C" WGPUFuture wgpuQueueOnSubmittedWorkDone(WGPUQueue queue, WGPUQueueWorkDoneCallbackInfo callback) {
  return watch(onSubmittedWorkDone(ref(queue)), callback);
}

extern "C" void wgpuQueueWriteBuffer(WGPUQueue queue, WGPUBuffer buffer,
    uint64_t offset, const void* data, size_t size) {
  writeBuffer(ref(queue), ref(buffer), double(offset), heap(),
      double(reinterpret_cast<uintptr_t>(data)), double(size));
}

extern "C" void wgpuQueueWriteTexture(WGPUQueue queue, const WGPUTexelCopyTextureInfo* destination,
    const void* data, size_t size, const WGPUTexelCopyBufferLayout* layout, const WGPUExtent3D* extent) {
  const auto entry = value(Value::writeLayout);
  copyLayout(entry, writeLayoutMirror, *layout);
  writeTexture(ref(queue),
      textureCopy(copyDestination, *destination),
      bytes(data, size), entry, copyExtent(*extent));
}

#define WGPU_REFS(type) \
  extern "C" void wgpu##type##AddRef(WGPU##type object) { addRef(object); } \
  extern "C" void wgpu##type##Release(WGPU##type object) { release(object); }
WGPU_REFS(CommandEncoder)
WGPU_REFS(RenderPassEncoder)
WGPU_REFS(CommandBuffer)
WGPU_REFS(Device)
WGPU_REFS(Queue)
WGPU_REFS(Instance)
extern "C" void wgpuBufferAddRef(WGPUBuffer buffer) { addRef(buffer); }
WGPU_REFS(Sampler)
WGPU_REFS(QuerySet)
WGPU_REFS(Texture)
WGPU_REFS(TextureView)
WGPU_REFS(ShaderModule)
WGPU_REFS(RenderPipeline)
WGPU_REFS(ComputePipeline)
WGPU_REFS(ComputePassEncoder)
WGPU_REFS(BindGroup)
WGPU_REFS(BindGroupLayout)
WGPU_REFS(PipelineLayout)
WGPU_REFS(RenderBundleEncoder)
WGPU_REFS(RenderBundle)
WGPU_REFS(ExternalTexture)
#undef WGPU_REFS

#ifdef PEACH_GRAPHITE_DIRECT
extern "C" WGPUQueue peach_frame_graphite_queue();

namespace peach_measure {
namespace {
enum Header { kCapture, kNextSpan, kNextKey, kNextInstance, kDropped, kPending };
constexpr uint32_t kSpanStride = 8;
constexpr uint32_t kCommitWord = 14;
constexpr int kSubmitToDone = 11;

struct KeyLocation {
  uint32_t offset;
  uint32_t length;
};

struct Capture {
  void* header;
  void* records;
  void* committed;
  void* keys;
  uint32_t capacity;
  uint32_t keyCapacity;
  uint32_t realm;
  uint32_t instance;
  double timeOrigin;
  double startedAt;
  std::map<std::string, KeyLocation> locations;

  ~Capture() {
    release(header);
    release(records);
    release(committed);
    release(keys);
  }

  void record(int work, double from, double to, const char* key) {
    const auto h = ref(header);
    if (atomicLoad(h, kCapture) == 0 || from < startedAt) return;
    const auto index = uint32_t(atomicAdd(h, kNextSpan, 1));
    if (index >= capacity) {
      atomicAdd(h, kDropped, 1);
      return;
    }
    const auto at = index * kSpanStride;
    const auto commit = 2 * at + kCommitWord;
    KeyLocation location{};
    if (key && key[0]) {
      const auto known = locations.find(key);
      if (known != locations.end()) {
        location = known->second;
      } else {
        const auto length = uint32_t(std::strlen(key));
        const auto offset = uint32_t(atomicAdd(h, kNextKey, length));
        if (uint64_t(offset) + length > keyCapacity) {
          atomicAdd(h, kDropped, 1);
          atomicStore(ref(committed), commit, -1);
          return;
        }
        copyBytes(ref(keys), bytes(key, length), double(offset));
        location = {offset, length};
        locations.emplace(key, location);
      }
    }
    const auto r = ref(records);
    const double span[] = {from, to, double(realm), double(instance), double(work),
        double(location.offset), double(location.length)};
    for (uint32_t field = 0; field < 7; ++field)
      if (!setIndexNumber(r, at + field, span[field])) __builtin_trap();
    atomicStore(ref(committed), commit, 1);
  }

  void finishPending() {
    const auto h = ref(header);
    atomicSub(h, kPending, 1);
    atomicNotify(h, kPending);
  }
};

std::shared_ptr<Capture> capture;

struct Fence {
  std::shared_ptr<Capture> capture;
  double submittedAt;
};
}  // namespace

extern "C" void peach_frame_breakdown_direct(Ref header, Ref records, Ref committed,
    Ref keys, uint32_t capacity, uint32_t keyCapacity, uint32_t realm, uint32_t instance,
    double timeOrigin, double startedAt) {
  if (sameValue(header, __builtin_wasm_ref_null_extern())) {
    capture.reset();
    return;
  }
  std::unique_ptr<Capture> next(new Capture{retain<void*>(header), retain<void*>(records),
      retain<void*>(committed), retain<void*>(keys), capacity, keyCapacity, realm, instance,
      timeOrigin, startedAt, {}});
  capture = std::move(next);
}

double begin() {
  return capture && atomicLoad(ref(capture->header), kCapture) == 1 ? monotonicNow() : -1;
}

void end(int work, double start, const char* key) {
  if (!capture || start < 0) return;
  const auto origin = capture->timeOrigin;
  capture->record(work, origin + start, origin + monotonicNow(), key);
}

void submitted() {
  if (!capture) return;
  const auto queue = peach_frame_graphite_queue();
  if (!queue) return;
  const auto h = ref(capture->header);
  atomicAdd(h, kPending, 1);
  if (atomicLoad(h, kCapture) != 1) {
    capture->finishPending();
    return;
  }
  auto callback = WGPUQueueWorkDoneCallbackInfo WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
  callback.mode = WGPUCallbackMode_AllowSpontaneous;
  callback.userdata1 = new Fence{capture, capture->timeOrigin + monotonicNow()};
  callback.callback = [](WGPUQueueWorkDoneStatus status, WGPUStringView, void* token, void*) {
    const std::unique_ptr<Fence> fence(static_cast<Fence*>(token));
    const auto& scope = fence->capture;
    if (status == WGPUQueueWorkDoneStatus_Success)
      scope->record(kSubmitToDone, fence->submittedAt, scope->timeOrigin + monotonicNow(), nullptr);
    scope->finishPending();
  };
  wgpuQueueOnSubmittedWorkDone(queue, callback);
}
}  // namespace peach_measure
#endif
