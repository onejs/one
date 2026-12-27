#pragma once
#include "webgpu_host_jsc.h"
#include <IOSurface/IOSurfaceRef.h>
@class CAMetalLayer;
inline PeachWebGPUPost PeachWebGPUBlockPost(void (^post)(void (^task)(void))) {
  return [post](PeachWebGPUTask task) { post(^{ task(); }); };
}
// post runs a block on the realm's thread as a task of its own, from any thread: dawn's completions use it
// to settle their promises, so they wake the realm themselves
JSObjectRef PeachWebGPUInstall(JSGlobalContextRef ctx, void (^post)(void (^task)(void)));
uint8_t* PeachWebGPUTypedArrayBytes(JSContextRef c, JSObjectRef view);
JSObjectRef PeachWebGPUMakeCanvasContext(JSGlobalContextRef ctx, CAMetalLayer* layer, uint32_t width, uint32_t height);
void PeachWebGPUResizeCanvasContext(JSObjectRef canvas, uint32_t width, uint32_t height);
// readTexture(device, texture, bitmap, settle): copies an offscreen canvas's frame back before
// transferToImageBitmap returns, and calls settle with its tight rgba rows
JSValueRef PeachWebGPUReadTexture(JSContextRef c, JSObjectRef, JSObjectRef, size_t argc, const JSValueRef argv[], JSValueRef* exc);
// presents every canvas that handed out a texture since the last call, like a browser at the end of a task.
// presenting returns what runs once the gpu has finished the work submitted before that present
void PeachWebGPUPresentAll(JSGlobalContextRef ctx, void (^(^presenting)(CAMetalLayer* layer))(void));
// a GPUTexture of this realm's device over an IOSurface's own memory: no upload and no copy. it is readable for
// the rest of the importing task and then expires, as a browser's external texture does. completed runs exactly
// once, on any thread, after the gpu has finished every read of it, including when the device is destroyed or lost
// first, or before a failed import throws. a device whose adapter cannot share IOSurfaces refuses
JSValueRef PeachWebGPUImportIOSurface(JSContextRef c, JSValueRef device, IOSurfaceRef surface, void (^completed)(void), JSValueRef* exception);
// installs canvasSurfacePool, canvasSurfaceTexture, canvasSurfaceFrame, surfaceShare, surfaceAdopt, surfaceRelease
// and surfacePixels on a realm's native object: an offscreen webgpu canvas draws into an IOSurface, its frames
// cross between realms of this process by token, and copyExternalImageToTexture copies them on the gpu
void PeachWebGPUInstallSurfaceFrames(JSContextRef c, JSObjectRef native);
// wraps an IOSurface (and optional MTLSharedEvent fence) as an ImageBitmap-shaped object that
// copyExternalImageToTexture imports on the GPU without copying pixels to JS
JSObjectRef PeachWebGPUMakeSurfaceBitmap(JSContextRef c, IOSurfaceRef surface,
    void* sharedEvent, uint64_t signaledValue, bool opaque);
// ends the task's IOSurface imports, submits what the task left pending and frees what finished gpu work held,
// at the end of each task
void PeachWebGPUProcessEvents();
// drop cached wrapper references before collection, then trim Dawn's reusable allocations
void PeachWebGPUReduceMemory(JSGlobalContextRef ctx);
// preloads Dawn's on-disk shader cache into memory on a background queue after first paint
void PeachWebGPUPrewarmCache();
