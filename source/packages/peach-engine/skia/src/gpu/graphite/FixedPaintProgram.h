/*
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_FixedPaintProgram_DEFINED
#define skgpu_graphite_FixedPaintProgram_DEFINED

#include "include/core/SkBlendMode.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkShader.h"
#include "include/core/SkSpan.h"
#include "src/core/SkColorSpacePriv.h"
#include "src/effects/colorfilters/SkBlendModeColorFilter.h"
#include "src/effects/colorfilters/SkComposeColorFilter.h"
#include "src/shaders/SkBlendShader.h"
#include "src/shaders/SkColorFilterShader.h"
#include "src/shaders/SkColorShader.h"
#include "src/shaders/SkLocalMatrixShader.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace skgpu::graphite {

// each packet evaluates a complete three-level blend tree. deeper expressions
// become fields consumed by a later packet; expression depth is not a gpu limit.
class FixedPaintProgram {
public:
    using ID = uint32_t;
    static constexpr ID kNone = std::numeric_limits<ID>::max();
    static constexpr int kLeafCount = 8;

    struct Node {
        ID fDst = kNone;
        ID fSrc = kNone;
        SkBlendMode fMode = SkBlendMode::kDst;
        const SkShader* fShader = nullptr;

        bool isLeaf() const { return fDst == kNone; }
    };

    struct Leaf {
        ID fNode = kNone;
        ID fField = kNone;
    };

    struct Packet {
        // heap order: interior slots 0..6, leaves 7..14.
        std::array<SkBlendMode, kLeafCount - 1> fModes;
        std::array<Leaf, kLeafCount> fLeaves;

        Packet() { fModes.fill(SkBlendMode::kDst); }
    };

    // dst is the color space the paint composes in, where its filters apply.
    FixedPaintProgram(const SkShader* root, SkColorSpace* dst)
            : FixedPaintProgram(Lower(root, dst)) {
        // tint filters can add blend nodes; the original tree determines whether the draw
        // needs a packet or keeps its specialized single-blend pipeline.
        fOriginalBlendCount = 0;
        std::vector<const SkShader*> pending{root};
        std::unordered_set<const SkShader*> visited;
        while (!pending.empty() && fOriginalBlendCount < 2) {
            const SkShader* shader = pending.back();
            pending.pop_back();
            if (!visited.insert(shader).second) {
                continue;
            }
            switch (as_SB(shader)->type()) {
                case SkShaderBase::ShaderType::kBlend: {
                    ++fOriginalBlendCount;
                    const auto* blend = static_cast<const SkBlendShader*>(shader);
                    pending.push_back(blend->dst().get());
                    pending.push_back(blend->src().get());
                    break;
                }
                case SkShaderBase::ShaderType::kLocalMatrix:
                    pending.push_back(static_cast<const SkLocalMatrixShader*>(shader)
                                              ->wrappedShader().get());
                    break;
                case SkShaderBase::ShaderType::kColorFilter:
                    pending.push_back(static_cast<const SkColorFilterShader*>(shader)
                                              ->shader().get());
                    break;
                default:
                    break;
            }
        }
    }

    explicit FixedPaintProgram(SkSpan<const Node> nodes, ID root) {
        // nodes are emitted after their operands by the native shader lowering.
        std::vector<int> heights(nodes.size());
        for (ID id = 0; id < nodes.size(); ++id) {
            const Node& node = nodes[id];
            fShaders.push_back(node.fShader);
            if (!node.isLeaf()) {
                ++fBlendCount;
                heights[id] = 1 + std::max(heights[node.fDst], heights[node.fSrc]);
            }
        }
        fOriginalBlendCount = fBlendCount;
        struct Frame {
            ID fPacket;
            ID fNode;
            int fSlot;
            int fDepth;
            int fSplitDepth;
        };

        // creating a packet precedes its dependencies; emitting it follows them.
        // explicit frames keep the host call stack independent of paint depth.
        std::vector<Frame> pending;
        std::unordered_map<ID, ID> fields;
        auto startPacket = [&](ID node) {
            ID packet = static_cast<ID>(fPackets.size());
            fPackets.emplace_back();
            fields.emplace(node, packet);
            // fill the lower packets first. cutting every three levels from the
            // root would turn a 128-leaf tree into 73 passes instead of 19.
            int split = heights[node] == 0 ? 3 : 1 + (heights[node] - 1) % 3;
            pending.push_back({packet, kNone, 0, 0, split});
            pending.push_back({packet, node, 0, 0, split});
            return packet;
        };

        fOutput = startPacket(root);
        while (!pending.empty()) {
            Frame frame = pending.back();
            pending.pop_back();
            if (frame.fNode == kNone) {
                fOrder.push_back(frame.fPacket);
                continue;
            }

            const Node& node = nodes[frame.fNode];
            bool needsField = !node.isLeaf() && frame.fDepth >= frame.fSplitDepth &&
                              heights[frame.fNode] > 3 - frame.fDepth;
            if (node.isLeaf() || needsField) {
                int leafSlot = frame.fSlot;
                while (leafSlot < kLeafCount - 1) {
                    leafSlot = 2 * leafSlot + 1;
                }
                int leafIndex = leafSlot - (kLeafCount - 1);
                Leaf& leaf = fPackets[frame.fPacket].fLeaves[leafIndex];
                leaf.fNode = frame.fNode;
                if (!node.isLeaf()) {
                    auto found = fields.find(frame.fNode);
                    if (found != fields.end()) {
                        leaf.fField = found->second;
                    } else {
                        // startPacket can grow fPackets, so retain no reference across it.
                        ID field = startPacket(frame.fNode);
                        fPackets[frame.fPacket].fLeaves[leafIndex].fField = field;
                    }
                }
                continue;
            }

            fPackets[frame.fPacket].fModes[frame.fSlot] = node.fMode;
            pending.push_back({frame.fPacket, node.fSrc, 2 * frame.fSlot + 2,
                               frame.fDepth + 1, frame.fSplitDepth});
            pending.push_back({frame.fPacket, node.fDst, 2 * frame.fSlot + 1,
                               frame.fDepth + 1, frame.fSplitDepth});
        }
    }

    const std::vector<Packet>& packets() const { return fPackets; }
    const std::vector<ID>& order() const { return fOrder; }
    const SkShader* shader(ID node) const { return fShaders[node]; }
    ID output() const { return fOutput; }
    int blendCount() const { return fBlendCount; }
    int originalBlendCount() const { return fOriginalBlendCount; }

private:
    struct Lowered {
        std::vector<Node> fNodes;
        std::vector<sk_sp<SkShader>> fOwned;
    };

    explicit FixedPaintProgram(Lowered lowered)
            : FixedPaintProgram({lowered.fNodes.data(), lowered.fNodes.size()},
                                static_cast<ID>(lowered.fNodes.size() - 1)) {
        fOwned = std::move(lowered.fOwned);
    }

    // a filtered solid color is one solid color. a blend color filter blends a solid source over
    // its input, so a tinted operand joins the tree as one more blend instead of keying its own
    // wrapper. a local matrix over a blend moves onto both operands, which evaluate at the same
    // coordinates, so transformed subtrees split into packets like any other.
    static const SkShader* Rewrite(const SkShader* shader, SkColorSpace* dst,
                                   std::vector<sk_sp<SkShader>>& owned) {
        const SkShader* inner = shader;
        const SkMatrix* matrix = nullptr;
        if (as_SB(shader)->type() == SkShaderBase::ShaderType::kLocalMatrix) {
            const auto* local = static_cast<const SkLocalMatrixShader*>(shader);
            inner = local->wrappedShader().get();
            matrix = &local->localMatrix();
        }
        auto moved = [&](sk_sp<SkShader> operand) {
            return matrix ? operand->makeWithLocalMatrix(*matrix) : operand;
        };
        switch (as_SB(inner)->type()) {
            case SkShaderBase::ShaderType::kBlend: {
                if (!matrix) {
                    return shader;
                }
                const auto* blend = static_cast<const SkBlendShader*>(inner);
                owned.push_back(SkShaders::Blend(blend->mode(), moved(blend->dst()),
                                                 moved(blend->src())));
                return owned.back().get();
            }
            case SkShaderBase::ShaderType::kColorFilter: {
                // graphite keys the filter over the shader and ignores the wrapper's alpha.
                const auto* filtered = static_cast<const SkColorFilterShader*>(inner);
                sk_sp<SkColorFilterBase> filter = filtered->filter();
                if (as_SB(filtered->shader())->type() == SkShaderBase::ShaderType::kColor) {
                    SkColorSpace* space = dst ? dst : sk_srgb_singleton();
                    const auto* color = static_cast<const SkColorShader*>(filtered->shader().get());
                    owned.push_back(SkShaders::Color(
                            filter->filterColor4f(color->color(), sk_srgb_singleton(), space),
                            sk_ref_sp(space)));
                    return owned.back().get();
                }
                sk_sp<SkShader> input = moved(filtered->shader());
                if (filter->type() == SkColorFilterBase::Type::kCompose) {
                    // a composed filter applies its inner half first, so only the outer half
                    // can become a blend over the inner half's output.
                    const auto* composed = static_cast<const SkComposeColorFilter*>(filter.get());
                    if (composed->outer()->type() != SkColorFilterBase::Type::kBlendMode) {
                        return shader;
                    }
                    input = SkColorFilterShader::Make(std::move(input), 1.0f, composed->inner());
                    filter = composed->outer();
                }
                if (filter->type() != SkColorFilterBase::Type::kBlendMode) {
                    return shader;
                }
                const auto* tint = static_cast<const SkBlendModeColorFilter*>(filter.get());
                owned.push_back(SkShaders::Blend(tint->mode(), std::move(input),
                                                 SkShaders::Color(tint->color(), nullptr)));
                return owned.back().get();
            }
            default:
                return shader;
        }
    }

    static Lowered Lower(const SkShader* root, SkColorSpace* dst) {
        std::vector<sk_sp<SkShader>> owned;
        struct Frame {
            const SkShader* fShader;
            bool fExit;
            const SkShader* fAlias;
        };
        std::vector<Node> nodes;
        std::unordered_map<const SkShader*, ID> ids;
        std::vector<Frame> pending{{root, false, nullptr}};
        while (!pending.empty()) {
            Frame frame = pending.back();
            pending.pop_back();
            if (ids.contains(frame.fShader)) {
                continue;
            }
            if (!frame.fExit) {
                const SkShader* rewritten = Rewrite(frame.fShader, dst, owned);
                if (rewritten != frame.fShader) {
                    // the original id resolves after the rewritten shader is lowered.
                    pending.push_back({frame.fShader, true, rewritten});
                    pending.push_back({rewritten, false, nullptr});
                    continue;
                }
            } else if (frame.fAlias) {
                ids.emplace(frame.fShader, ids.at(frame.fAlias));
                continue;
            }
            if (as_SB(frame.fShader)->type() != SkShaderBase::ShaderType::kBlend) {
                ids.emplace(frame.fShader, static_cast<ID>(nodes.size()));
                nodes.push_back({kNone, kNone, SkBlendMode::kDst, frame.fShader});
                continue;
            }
            const auto* blend = static_cast<const SkBlendShader*>(frame.fShader);
            if (frame.fExit) {
                ids.emplace(frame.fShader, static_cast<ID>(nodes.size()));
                nodes.push_back({ids.at(blend->dst().get()), ids.at(blend->src().get()),
                                 blend->mode(), frame.fShader});
            } else {
                pending.push_back({frame.fShader, true, nullptr});
                pending.push_back({blend->src().get(), false, nullptr});
                pending.push_back({blend->dst().get(), false, nullptr});
            }
        }
        return {std::move(nodes), std::move(owned)};
    }

    // shaders created by Rewrite, referenced by fShaders.
    std::vector<sk_sp<SkShader>> fOwned;
    std::vector<Packet> fPackets;
    std::vector<ID> fOrder;
    std::vector<const SkShader*> fShaders;
    ID fOutput;
    int fBlendCount = 0;
    int fOriginalBlendCount = 0;
};

}  // namespace skgpu::graphite

#endif
