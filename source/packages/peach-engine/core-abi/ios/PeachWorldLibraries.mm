#include <JavaScriptCore/JavaScript.h>

#if PEACH_NATIVE_GAME_PHYSICS || PEACH_NATIVE_GAME_KTX2

#include "../world/libraries.h"

using namespace peach::world::libraries;

namespace {
#if PEACH_NATIVE_GAME_PHYSICS
constexpr Library physics{"@rpath/OnePhysics.framework/OnePhysics", "one_game_create_physics",
    "__peachCreatePhysics", "one/game/physics could not load OnePhysics.framework"};
#endif
#if PEACH_NATIVE_GAME_KTX2
constexpr Library ktx2{"@rpath/OneKtx2.framework/OneKtx2", "one_game_transcode_ktx2",
    "__peachTranscodeKtx2", "Scene.texture could not load OneKtx2.framework"};
#endif
}

void PeachInstallWorldLibraries(JSContextRef ctx) {
#if PEACH_NATIVE_GAME_PHYSICS
  install<physics>(ctx);
#endif
#if PEACH_NATIVE_GAME_KTX2
  install<ktx2>(ctx);
#endif
}

#else

void PeachInstallWorldLibraries(JSContextRef) {}

#endif
