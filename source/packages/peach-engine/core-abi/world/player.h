#pragma once

#include "jsc.h"
#include "renderer.h"
#include "../../native/core/input/world_web.h"
#include <functional>

namespace peach::world {

// what a native host gives a one/game world player: the frame's texture and its present, a frame
// request (or a detach), and a later call of a protected callback on the app thread
struct PlayerHost {
  JSGlobalContextRef context;
  std::function<wgpu::Texture(peach_node node, const wgpu::Device& device, uint32_t width, uint32_t height)> acquire;
  std::function<void(peach_node node, const wgpu::Device& device, const wgpu::Texture& texture)> present;
  std::function<void(peach_node node, uint32_t id, bool detach)> wake;
  std::function<void(JSObjectRef callback)> invoke;
  // whether the page forwards the canvas's pointer events, the host reading none itself
  bool pagePointers = false;
};

// __peachStartWorldRenderer(node, world, shader, schema, resources): the world's player function.
// id is the player's key for playerEvent
JSValueRef startPlayer(JSContextRef context, size_t count, const JSValueRef args[], PlayerHost host,
    uint32_t& id, JSValueRef* exception);
// a frame, pointer, detach or destroy for the player, as attachOneWorld delivers them
double playerEvent(uint32_t owner, WebWorldOp op, double a, double b, double c, double d, double e,
    double f, double g);
// draws each active player's frame, and whether any still animates
bool playerFrames(double time);

}
