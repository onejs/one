#ifndef PEACH_CORE_SCENE_PRODUCER_H_
#define PEACH_CORE_SCENE_PRODUCER_H_

// one native publisher for every scene producer. the app worker and the shell
// worker each bind one SceneCommitRing (frozen layout, scene_commit_ring.h) at boot, then publish a surface root as one
// peach_scene_batch after each commit. the compositor reads every producer's
// ring natively (peach/composite/frame_ingest.h); the shell also reads the app ring
// for the surfaces it composes. nothing travels by postMessage tree deltas and
// no javascript runs between a commit and its publish. live frames (canvas
// maps, remote streams, tenant live ports) are shared pixel surfaces
// (pixel_surface.h) written by their producer, never per-frame messages.

#include <cstdint>
#include <span>
#include <string_view>

#include "peach_core.h"
#include "peach_core_scene.h"

namespace peach_core_scene {

#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
void recordRemoteScenePresentation(uint32_t key, uint32_t generation, int rootSlot);
// an animation moved this node on the compositor, which no import marks
void recordPresentedStyle(int slot);
void trackRepublishedSurface(uint32_t key);
#endif

// the scene commit ring header in bytes (scene_commit_ring.h, scene-commit-ringContract.ts);
// peach_scene_abi reports it so a host built for another layout refuses to bind
inline constexpr uint32_t kSceneRingHeaderBytes = 40;

enum class SceneProducer : uint32_t {
  kApp = 0,
  kShell = 1,
  // a native widget module; the compositor binds its ring under the tenant id it
  // assigned at mount and reaches the root through a shared-source portal
  kWidget = 2,
};

// surface ids carried in peach_scene_batch.owner.surface. 0-2 keep the app
// ordinals scene_ring_reader.cpp already uses.
enum SceneSurface : uint32_t {
  kSurfaceApp = 0,
  kSurfaceAuxOne = 1,       // "app:one"
  kSurfaceAuxTwo = 2,       // "app:two"
  kSurfaceShell = 3,        // home, switcher and the shell's own views
  kSurfaceShellOverlay = 4, // os chrome above every app (shell/shell_chrome_scene.h)
  kSurfaceCount = 5,
  // a widget publishes its one tree here; it is not a compositor surface
  kSurfaceWidget = 16,
};

// the compositor binds the shell's ring under this tenant id; app tenants keep
// their own ids. 2^53 - 2 stays an exact javascript number for the one cold bind.
inline constexpr uint64_t kShellTenant = (uint64_t{1} << 53) - 2;

struct RingPublication {
  peach_status status = PEACH_OK;
  uint32_t transaction = 0;
  uint32_t length = 0;
  bool full = false;
  // the packet waits for the binding its receivers post beside it
  bool waits = false;
};

// once at boot. the ring is its own shared WebAssembly.Memory, reached through
// the relay functions scripts/scene-commit-ring.wat installs in the engine table
// at tableBase (reserve, write, stage, publish, cancel, wrap, fullRequested, applied), the same relays
// composite/scene_ring_reader.cpp and peach_react_bind_anim_ring_writer use
// publisher is the tenant id the compositor bound the ring under (kShellTenant
// for the shell). tableBase 0 unbinds
peach_status bindProducerRing(SceneProducer producer, int tableBase, uint32_t capacity,
                              uint64_t publisher);
bool producerRingBound(SceneProducer producer);
// zero when applied, otherwise the packet end plus one to pass back on the next read
double pendingUiScene(double pending);

// a publishSurface flag, beside PEACH_SCENE_FULL: the surface takes touches, so
// its hit records go with the packet
inline constexpr uint32_t kPublishInteractive = 1u << 31;
// a publishSurface flag: the trailer and a sequence alone, for a surface whose
// scene did not change but whose receivers have something new
inline constexpr uint32_t kPublishMetadata = 1u << 30;
// a publishSurface flag: the packet also waits for its binding when it is full,
// removes nodes or declares splits
inline constexpr uint32_t kPublishWaitOnStructure = 1u << 29;
// the ui worker publishes its native children with the app nodes it imported
inline constexpr uint32_t kPublishImported = 1u << 28;

// publishes `root` for `surface`, entering only subtrees that changed since that
// surface's last publish (scene_publish.h); root 0 retires the surface
// the ring's 16-byte publication trailer (composite AppScenePublication)
struct PublicationTrailer {
  uint32_t layoutRevision = 0;
  uint32_t viewportRevision = 0;
  // bit 0 waits for bindings, bit 1 layoutRevision is present, bit 2 producer motion
  uint32_t flags = 0;
  // readiness (0 empty, 1 pending symbols, 2 ready, 3 loading) | 4 replacing
  // | 8 replacement ready | 16 present | 32 awaiting host
  uint32_t content = 0;
};

RingPublication publishSurface(SceneProducer producer, uint32_t surface, uint32_t generation,
                               peach_node root, uint32_t flags,
                               const PublicationTrailer& trailer = {},
                               std::span<const uint8_t> graph = {});

// a shell packet that carries surface programs (shell/surface_programs.h words)
// instead of a scene: the batch header with this version, then the words
inline constexpr uint32_t kSurfaceProgramBatch = 2;
RingPublication publishSurfacePrograms(std::span<const double> words, bool launching);

// request a card image from an app surface's last presented backing.
// generation zero releases the image without reading a surface.
inline constexpr uint32_t kSwitcherSnapshotBatch = 3;
RingPublication publishSwitcherSnapshot(uint32_t surface, uint32_t generation, std::string_view app);

// scene_slots.cpp: publishes request.root as one packet written through `writer`
// (the ring's write relay: offset, source, length), `capacity` bytes at most
struct RingPacket {
  peach_status status;
  uint32_t length;
  bool full;
};
// guests carries each node's guest props (an app's; the shell's own nodes have none)
RingPacket publishSceneTo(const peach_scene_batch& request, size_t capacity, uintptr_t writer,
                          bool interactive, bool guests, bool imported);
RingPacket publishMetadataTo(const peach_scene_owner& owner, size_t capacity, uintptr_t writer,
                             peach_node node, std::span<const uint8_t> graph);
// scene_slots.cpp: the next packet of every surface `publisher` owns is full
void requestFullScenes(uint64_t publisher);

}  // namespace peach_core_scene

extern "C" {
// the one boot-time call from the worker that allocated the region
// publisher is ignored for the shell, which always publishes as kShellTenant
int peach_scene_producer_bind(uint32_t producer, int tableBase, uint32_t capacity, uint64_t publisher);
}

#endif  // PEACH_CORE_SCENE_PRODUCER_H_
