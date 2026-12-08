#include "layer_hosts.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace peach_composite {
namespace {
std::unordered_map<uint32_t, LayerHostSurface> surfaces;
uint64_t revision = 0;
}

uint64_t publishLayerHost(LayerHostKey key, const std::array<double, 4>& bounds) {
    if (!key.node || !key.surface ||
        !(key.surfaceGeneration >= 0) || !std::isfinite(key.surfaceGeneration) ||
        !std::all_of(bounds.begin(), bounds.end(), [](double edge) { return std::isfinite(edge); }) ||
        !(bounds[0] < bounds[2] && bounds[1] < bounds[3]))
        return 0;

    auto& surface = surfaces[key.surface];
    if (key.surfaceGeneration < surface.generation) return 0;
    if (key.surfaceGeneration > surface.generation) {
        surface.generation = key.surfaceGeneration;
        surface.hosts.clear();
    }
    surface.revision = ++revision;
    surface.hosts.insert_or_assign(key.node, LayerHost{key, surface.revision, bounds});
    return surface.revision;
}

void withdrawLayerHost(LayerHostKey key, uint64_t contentRevision) {
    const auto found = surfaces.find(key.surface);
    if (found == surfaces.end() || found->second.generation != key.surfaceGeneration) return;
    auto& surface = found->second;
    const auto host = surface.hosts.find(key.node);
    if (host == surface.hosts.end() || host->second.contentRevision != contentRevision) return;
    surface.hosts.erase(host);
    surface.revision = ++revision;
}

void resetLayerHosts() { surfaces.clear(); }

const LayerHostSurface* layerHosts(uint32_t surface) {
    const auto found = surfaces.find(surface);
    return found == surfaces.end() ? nullptr : &found->second;
}

}  // namespace peach_composite
