#ifndef PEACH_COMPOSITE_LAYER_HOSTS_H_
#define PEACH_COMPOSITE_LAYER_HOSTS_H_

#include <array>
#include <cstdint>
#include <map>

namespace peach_composite {

struct LayerHostKey {
    uint64_t node = 0;
    uint32_t surface = 0;
    double surfaceGeneration = 0;
};

struct LayerHost {
    LayerHostKey key;
    uint64_t contentRevision;
    // the children's recorded ink in the host's local points, left/top/right/bottom.
    std::array<double, 4> contentsBounds;
};

struct LayerHostSurface {
    double generation = 0;
    uint64_t revision = 0;
    std::map<uint64_t, LayerHost> hosts;
};

uint64_t publishLayerHost(LayerHostKey key, const std::array<double, 4>& contentsBounds);
void withdrawLayerHost(LayerHostKey key, uint64_t contentRevision);
void resetLayerHosts();

// borrowed until the producer changes this surface's publication.
const LayerHostSurface* layerHosts(uint32_t surface);

}  // namespace peach_composite

#endif
