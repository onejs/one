/*
 * Copyright 2022 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_render_AnalyticRRectRenderStep_DEFINED
#define skgpu_graphite_render_AnalyticRRectRenderStep_DEFINED

#include "src/core/SkVx.h"
#include "src/gpu/graphite/Renderer.h"
#include "src/gpu/graphite/ResourceTypes.h"

#include <string>

namespace skgpu::graphite {

class DrawParams;
class DrawWriter;
class PipelineDataGatherer;
class StaticBufferManager;

class AnalyticRRectRenderStep final : public RenderStep {
public:
    // l1 ramps edge coverage over the L1 norm of the device-space gradient instead of its length
    AnalyticRRectRenderStep(Layout, StaticBufferManager*, bool l1);

    ~AnalyticRRectRenderStep() override;

    std::string vertexSkSL(const RootNodesInfo&) const override;
    const char* fragmentCoverageSkSL() const override;

    // the analytic steps use a common varying layout with their own coverage expressions.
    static SkSpan<const Varying> SharedCoverageVaryings();

    void writeVertices(DrawWriter*,
                       StorageContext*,
                       const DrawParams&,
                       uint32_t ssboIndex) const override;
    void writeUniformsAndTextures(const DrawParams&, PipelineDataGatherer*) const override;

private:
    // Points to the static buffers holding the fixed indexed vertex template for drawing instances.
    BindBufferInfo fVertexBuffer;
    BindBufferInfo fIndexBuffer;
    bool fL1;
};

}  // namespace skgpu::graphite

#endif // skgpu_render_AnalyticRRectRenderStep_DEFINED
