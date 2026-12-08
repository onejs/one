#pragma once

#include "../core/host_handle.h"
#include "../core/runtime_value.h"
#include <cstdint>
#include <string>
#include <vector>

// native C++ host operations for the presentation book (presentation_host.cpp)
namespace peach_animation::host {
using peach::services::Value;

peach::HostHandle deref(peach_handle handle);
void raise(const char* message);
void reportError(peach_handle host, const char* message);

int entryToken(peach_handle client);
void setEntryToken(peach_handle client, int token);

struct LaneBinding {
  Value readers;
  Value snapshot;
  uint64_t targetNode = 0;
  double styleEpoch = -1;
  double wireRevision = -1;
};
struct AppliedStyle {
  peach::HostHandle snapshot;
  uint64_t targetNode = 0;
  double styleEpoch = -1;
  double wireRevision = -1;
};
// takes constant template updates on `node`, clearing the binding when pointerEvents changed
void updateConstantEntry(peach_handle host, peach_handle entry, peach_handle next, peach_handle node,
                         bool pointer, std::shared_ptr<LaneBinding> binding);
// acquires `lease` on `node` through driven_style.cpp; returns whether the style lease changed/bound
bool acquireEntryLease(peach_handle host, peach_handle entry, peach_handle node, const Value& lease);

struct NodeFacts {
  bool present = false;
  int slot = -1;
  double epoch = 0;
  // the style's lease handle (animatedStyleOwnsLaneKeys)
  int lease = 0;
  bool glassRect = false, svg = false;
};
NodeFacts nodeFacts(peach_handle node);

enum LaneProgram { kLaneUncompiled, kLaneRefused, kLaneCompiled };
// client.lane and client.laneNode
struct LaneFacts {
  int program = kLaneUncompiled;
  // whether the client has a nativeEntry
  bool installed = false;
  int writer = 0, rectCount = 0, glassCount = 0;
  bool glassOpacity = false, layoutFrame = false;
  int heldInsets = 0, layoutKeys = 0;
  // whether layoutKeys, and layoutKeys with heldInsets, name minHeight
  bool layoutMinHeight = false, insetMinHeight = false;
  NodeFacts node;
  bool present() const { return program == kLaneCompiled; }
};
// the facts of client.laneNode
NodeFacts laneNodeFacts(peach_handle client);
// client.laneNode
peach::HostHandle laneNode(peach_handle client);
// reads the text keys of `updates` and drops any masked keys in place
Value textFields(const Value& updates);
void omitText(Value& updates, unsigned mask);
Value insetSamples(peach_handle host, peach_handle node, unsigned needed);
bool insetControlled(const Value& templ, int index);
void laneSeed(peach_handle host, peach_handle node);
bool laneAndroid(peach_handle host);
// the style readers of a lane program's lanes (peach_scene_program::CompiledLane::readers) on node
Value laneValues(peach_handle host, peach_handle node, int id, const Value& readers);
Value laneReaders(peach_handle host, peach_handle client, peach_handle node, int id, const Value& plan);
void laneAttach(peach_handle host, peach_handle client, peach_handle node, LaneBinding& binding,
                const std::vector<std::string>& parameters, const std::vector<std::string>& objects);
bool laneObjectCurrent(std::shared_ptr<AppliedStyle> applied, peach_handle node);
std::shared_ptr<AppliedStyle> laneCaptureObject(peach_handle client, peach_handle node, const Value& updates);
int laneCompare(std::shared_ptr<LaneBinding> binding, peach_handle node);
bool laneReasserts(std::shared_ptr<LaneBinding> binding, peach_handle client, peach_handle node,
                   const std::vector<std::string>& keys);
peach::HostHandle laneRelease(peach_handle client, const Value& readers, bool bound);
int laneHandbackBegin(peach_handle node, Value& updates, peach_handle endpoint);
Value laneRestored(const LaneBinding& binding, peach_handle node, const Value& updates,
                   const std::vector<std::string>& keys);
void laneRestore(peach_handle host, peach_handle node, const Value& restored, bool filter);

enum ObjectApply { kApplyMissing, kApplyChanged, kApplyUnchanged };
int applyObject(peach_handle apply, uint64_t node, const Value& updates);
void slotSeeds(peach_handle slots, double* seeds);
void slotInputs(peach_handle slots, const int32_t* packet);
void slotOwners(peach_handle slots, double* packet);

// the client's template projected over the values of its slots; undefined unless a plain object
Value projectObject(const Value* input, peach_handle client, const std::vector<double>& slots,
                    const double* values);
}
