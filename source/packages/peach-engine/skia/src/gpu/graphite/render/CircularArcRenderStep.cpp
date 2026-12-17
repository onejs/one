/*
 * Copyright 2024 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include "src/gpu/graphite/render/CircularArcRenderStep.h"

#include "include/core/SkArc.h"
#include "include/core/SkM44.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"
#include "include/core/SkScalar.h"
#include "include/private/SkAssert.h"
#include "include/private/SkDebug.h"
#include "include/private/SkEnumBitMask.h"
#include "src/core/SkSLTypeShared.h"
#include "src/gpu/BufferWriter.h"
#include "src/gpu/graphite/Attribute.h"
#include "src/gpu/graphite/BufferManager.h"
#include "src/gpu/graphite/DrawOrder.h"
#include "src/gpu/graphite/DrawParams.h"
#include "src/gpu/graphite/DrawTypes.h"
#include "src/gpu/graphite/DrawWriter.h"
#include "src/gpu/graphite/PipelineData.h"
#include "src/gpu/graphite/geom/Geometry.h"
#include "src/gpu/graphite/geom/Shape.h"
#include "src/gpu/graphite/geom/Transform.h"
#include "src/gpu/graphite/render/AnalyticRRectRenderStep.h"
#include "src/gpu/graphite/render/CommonDepthStencilSettings.h"

#include <utility>

// This RenderStep is used to render filled circular arcs and stroked circular arcs that
// don't include the center. Currently it only supports butt caps but will be extended
// to include round caps.
//
// Each arc is represented by a single instance. The instance attributes are enough to
// describe the given arc types without relying on uniforms to define its operation.
// The attributes encode shape as follows:

// float4 centerScales - used to transform the vertex data into local space.
//    The vertex data represents interleaved octagons that are respectively circumscribed
//    and inscribed on a unit circle, and have to be transformed into local space.
//    So the .xy values here are the center of the arc in local space, and .zw its outer and inner
//    radii, respectively. If the vertex is an outer vertex its local position will be computed as
//         centerScales.xy + position.xy * centerScales.z
//    Otherwise it will be computed as
//         centerScales.xy + position.xy * centerScales.w
//    We can tell whether a vertex is an outer or inner vertex by looking at the sign
//    of its z component. This z value is also used to compute half-pixel anti-aliasing offsets
//    once the vertex data is transformed into device space.
// float3 radiiAndFlags - in the fragment shader we will pass an offset in unit circle space to
//    determine the circle edge and for use for clipping. The .x value here is outerRadius+0.5 and
//    will be compared against the unit circle radius (i.e., 1.0) to compute the outer edge. The .y
//    value is innerRadius-0.5/outerRadius+0.5 and will be used as the comparison point for the
//    inner edge. The .z value is a flag which indicates whether fragClipPlane1 is for intersection
//    (+) or for union (-), and whether to set up rounded caps (-2/+2).
// float3 geoClipPlane - For very thin acute arcs, because of the 1/2 pixel boundary we can get
//    non-clipped artifacts beyond the center of the circle. To solve this, we clip the geometry
//    so any rendering doesn't cross that point.

// In addition, these values will be passed to the fragment shader:
//
// float3 fragClipPlane0 - the arc will always be clipped against this half plane, and passed as
//    the varying clipPlane.
// float3 fragClipPlane1 - for convex/acute arcs, we pass this via the varying isectPlane to clip
//    against this and multiply its value by the ClipPlane clip result. For concave/obtuse arcs,
//    we pass this via the varying unionPlane which will clip against this and add its value to the
//    ClipPlane clip result. This is controlled by the flag value in radiiAndFlags: if the
//    flag is > 0, it's passed as isectClip, if it's < 0 it's passed as unionClip. We set default
//    values for the alternative clip plane that end up being a null clip.
// float  roundCapRadius - this is computed in the vertex shader. If we're using round caps (i.e.,
//    if abs(flags) > 1), this will be half the distance between the outer and inner radii.
//    Otherwise it will be 0 which will end up zeroing out any round cap calculation.
// float4 inRoundCapPos - locations of the centers of the round caps in normalized space. This
//    will be all zeroes if not needed.

namespace skgpu::graphite {

static constexpr float kOctOffset = 0.41421356237f; // sqrt(2) - 1
static constexpr SkScalar kCosPi8 = 0.923579533f;
static constexpr SkScalar kSinPi8 = 0.382683432f;

// Represents the per-vertex attributes used in each instance.
struct Vertex {
    // Unit circle local space position (.xy) and AA offset (.z)
    SkV3 fPosition;
};

static constexpr int kVertexCount = 18;

static void write_vertex_buffer(VertexWriter writer) {
    // Normalized geometry for octagons that circumscribe/inscribe a unit circle.

    // Directional offset for anti-aliasing.
    // Also used as marker for whether this is an outer or inner vertex.
    static constexpr float kOuterAAOffset = 0.5f;
    static constexpr float kInnerAAOffset = -0.5f;

    static constexpr SkV3 kOctagonVertices[kVertexCount] = {
        {-kOctOffset, -1,          kOuterAAOffset},
        {-kSinPi8,    -kCosPi8,    kInnerAAOffset},
        { kOctOffset, -1,          kOuterAAOffset},
        {kSinPi8,     -kCosPi8,    kInnerAAOffset},
        { 1,          -kOctOffset, kOuterAAOffset},
        {kCosPi8,     -kSinPi8,    kInnerAAOffset},
        { 1,           kOctOffset, kOuterAAOffset},
        {kCosPi8,      kSinPi8,    kInnerAAOffset},
        { kOctOffset,  1,          kOuterAAOffset},
        {kSinPi8,      kCosPi8,    kInnerAAOffset},
        {-kOctOffset,  1,          kOuterAAOffset},
        {-kSinPi8,     kCosPi8,    kInnerAAOffset},
        {-1,           kOctOffset, kOuterAAOffset},
        {-kCosPi8,     kSinPi8,    kInnerAAOffset},
        {-1,          -kOctOffset, kOuterAAOffset},
        {-kCosPi8,    -kSinPi8,    kInnerAAOffset},
        {-kOctOffset, -1,          kOuterAAOffset},
        {-kSinPi8,    -kCosPi8,    kInnerAAOffset},
    };

    if (writer) {
        writer << kOctagonVertices;
    } // otherwise static buffer creation failed, so do nothing; Context initialization will fail.
}

// the non-AA fill template is the nondegenerate part of Ganesh FillRRectOp's circle mesh.
// position.xy is the corner radius outset; abs(z) identifies TL/TR/BR/BL.
// negative z marks the solid interior octagon rather than analytic corner coverage.
static constexpr float kFillOctOffset = 1.f / (1.f + SK_ScalarRoot2Over2);
static constexpr SkV3 kNonAAFillVertices[] = {
    {0, -1, -4}, {0, 1, -1}, {1, 0, -1}, {-1, 0, -2},
    {0, 1, -2}, {0, -1, -3}, {-1, 0, -3}, {1, 0, -4},
    {0, 1, 1}, {1, 0, 1}, {kFillOctOffset, 0, 1}, {0, kFillOctOffset, 1},
    {-1, 0, 2}, {0, 1, 2}, {0, kFillOctOffset, 2}, {-kFillOctOffset, 0, 2},
    {0, -1, 3}, {-1, 0, 3}, {-kFillOctOffset, 0, 3}, {0, -kFillOctOffset, 3},
    {1, 0, 4}, {0, -1, 4}, {0, -kFillOctOffset, 4}, {kFillOctOffset, 0, 4},
};
static constexpr uint16_t kNonAAFillIndices[] = {
    0, 1, 7, 1, 2, 7, 7, 2, 6, 2, 3, 6, 6, 3, 5, 3, 4, 5,
    8, 11, 9, 11, 9, 10,
    12, 15, 13, 15, 13, 14,
    16, 19, 17, 19, 17, 18,
    20, 23, 21, 23, 21, 22,
};
static constexpr unsigned int kNonAAFillIndexCount = std::size(kNonAAFillIndices);
static constexpr Varying kNonAAFillVaryings[] = {
    // Normalized offset vector plus radii
    {"circleEdge", SkSLType::kFloat4},
    // Half-planes used to clip to arc shape.
    {"clipPlane", SkSLType::kFloat3},
    {"isectPlane", SkSLType::kFloat3},
    {"unionPlane", SkSLType::kFloat3},
    // Roundcap data
    {"roundCapRadius", SkSLType::kFloat},
    {"roundCapPos", SkSLType::kFloat4},
};

CircularArcRenderStep::CircularArcRenderStep(Layout layout, StaticBufferManager* bufferManager,
                                             bool nonAAFill)
        : RenderStep(layout,
                     nonAAFill ? RenderStepID::kCircularFillNonAA : RenderStepID::kCircularArc,
                     Flags::kPerformsShading | Flags::kEmitsCoverage | Flags::kAppendInstances |
                     (nonAAFill ? Flags::kNone : Flags::kOutsetBoundsForAA),
                     /*uniforms=*/{},
                     nonAAFill ? PrimitiveType::kTriangles : PrimitiveType::kTriangleStrip,
                     kDirectDepthLessPass,
                     /*staticAttrs=*/{{
                             {"position", VertexAttribType::kFloat3, SkSLType::kFloat3},
                     }},
                     /*appendAttrs=*/{{
                             // Center plus radii, used to transform to local position
                             {"centerScales", VertexAttribType::kFloat4, SkSLType::kFloat4},
                             // Outer (device space) and inner (normalized) radii
                             // + flags for determining clipping and roundcaps
                             {"radiiAndFlags", VertexAttribType::kFloat3, SkSLType::kFloat3},
                             // Clips the geometry for acute arcs
                             {"geoClipPlane", VertexAttribType::kFloat3, SkSLType::kFloat3},
                             // Clip planes sent to the fragment shader for arc extents
                             {"fragClipPlane0", VertexAttribType::kFloat3, SkSLType::kFloat3},
                             {"fragClipPlane1", VertexAttribType::kFloat3, SkSLType::kFloat3},
                             // Roundcap positions, if needed
                             {"inRoundCapPos", VertexAttribType::kFloat4, SkSLType::kFloat4},
                             {"inRoundCapRadius", VertexAttribType::kFloat, SkSLType::kFloat},
                             {"depth", VertexAttribType::kFloat, SkSLType::kFloat},
                             {"ssboIndex", VertexAttribType::kUInt, SkSLType::kUInt},

                             {"mat0", VertexAttribType::kFloat3, SkSLType::kFloat3},
                             {"mat1", VertexAttribType::kFloat3, SkSLType::kFloat3},
                             {"mat2", VertexAttribType::kFloat3, SkSLType::kFloat3},
                     }},
                     /*storageUniforms=*/{},
                     // The arc's circle edge, clip planes and round cap travel in the analytic
                     // steps' shared varyings so arcs compile their fragment module. The non-AA
                     // fill's coverage takes fwidth, which WGSL allows only in uniform control
                     // flow, so it keeps its own varyings and coverage.
                     /*varyings=*/nonAAFill ? SkSpan<const Varying>(kNonAAFillVaryings)
                                            : AnalyticRRectRenderStep::SharedCoverageVaryings())
        , fNonAAFill(nonAAFill) {
    if (fNonAAFill) {
        auto vertices = bufferManager->getVertexWriter(std::size(kNonAAFillVertices), sizeof(Vertex),
                                                       &fVertexBuffer);
        if (vertices) {
            vertices << kNonAAFillVertices;
        }
        auto indices = bufferManager->getIndexWriter(sizeof(kNonAAFillIndices), &fIndexBuffer);
        if (indices) {
            indices << kNonAAFillIndices;
        }
        return;
    }
    // Initialize the static buffer we'll use when recording draw calls.
    // NOTE: Each instance of this RenderStep gets its own copy of the data. Since there should only
    // ever be one CircularArcRenderStep at a time, this shouldn't be an issue.
    write_vertex_buffer(bufferManager->getVertexWriter(kVertexCount, sizeof(Vertex),
                                                       &fVertexBuffer));
}

CircularArcRenderStep::~CircularArcRenderStep() {}

std::string CircularArcRenderStep::vertexSkSL(const RootNodesInfo&) const {
    if (fNonAAFill) {
        return "float cornerID = abs(position.z);\n"
               "float2 corner = float2(cornerID == 1.0 || cornerID == 4.0 ? -1.0 : 1.0,"
                                     "cornerID <= 2.0 ? -1.0 : 1.0);\n"
               "float2x2 skew = float2x2(mat0.xy, mat1.xy) * centerScales.z;\n"
               "float2 pixelLength = inversesqrt(float2(dot(skew[0], skew[0]),"
                                                      "dot(skew[1], skew[1])));\n"
               "float2 axisWidth = abs(skew[0] * pixelLength.x) +"
                                  "abs(skew[1] * pixelLength.y);\n"
               "float2 aaRadius = axisWidth * pixelLength * 0.5;\n"
               "float coverageMultiplier = 1.0 / (max(aaRadius.x, 1.0) * max(aaRadius.y, 1.0));\n"
               "float2 radii = float2(1.0);\n"
               "bool linear = position.z < 0.0;\n"
               "if (any(greaterThan(aaRadius, float2(1.0)))) {"
                   "corner = max(abs(corner), aaRadius) * sign(corner);"
                   "radii = float2(0.0);"
               "}\n"
               "if (any(lessThan(radii, aaRadius * 1.5))) {"
                   "radii = float2(0.0); linear = true;"
               "} else {"
                   "radii = clamp(radii, pixelLength * 1.5, 2.0 - pixelLength * 1.5);"
                   // Ganesh keeps neighboring corners at least 1/16 physical pixel apart.
                   "float2 spacing = 2.0 - 2.0 * radii;"
                   "radii -= max(pixelLength * 0.0625 - spacing, float2(0.0)) * 0.5;"
               "}\n"
               "float2 localPos = centerScales.xy + (corner + position.xy * radii) * centerScales.z;\n"
               "float3 devPos = float3x3(mat0, mat1, mat2) * localPos.xy1;\n"
               "float4 devPosition = float4(roundEven(devPos.xy * 16.0) / 16.0, depth, 1.0);\n"
               "stepLocalCoords = localPos;\n"
               "circleEdge = linear ? float4(0.0, position.z < 0.0 ? coverageMultiplier : 0.0, 0.0, 0.0) :"
                   "float4(2.0 - abs(position.x), 1.0 - abs(position.y), -1.0, 0.0);\n"
               "clipPlane = isectPlane = unionPlane = float3(0.0);\n"
               "roundCapRadius = 0.0; roundCapPos = float4(0.0);\n";
    }
    // Returns the body of a vertex function, which must define a float4 devPosition variable and
    // must write to an already-defined float2 stepLocalCoords variable.
    return "float4 circleEdge; float3 clipPlane, isectPlane, unionPlane;"
           "float roundCapRadius; float4 roundCapPos;\n"
           "float4 devPosition = circular_arc_vertex_fn("
                   // Static Data Attributes
                   "position, "
                   // Append Data Attributes
                   "centerScales, radiiAndFlags, geoClipPlane, fragClipPlane0, fragClipPlane1, "
                   "inRoundCapPos, inRoundCapRadius, depth, float3x3(mat0, mat1, mat2), "
                   // Varyings
                   "circleEdge, clipPlane, isectPlane, unionPlane, "
                   "roundCapRadius, roundCapPos, "
                   // Render Step
                   "stepLocalCoords);\n"
                   // android SwiftShader interpolates circles from 4-bit projected vertices.
                   "if (radiiAndFlags.z == 0.5) {"
                       "devPosition.xy = roundEven(devPosition.xy * 16.0) / 16.0;"
                   "}\n"
           "jacobian = circleEdge; edgeDistances = float4(clipPlane, roundCapRadius);"
           "xRadii = float4(isectPlane, 0.0); yRadii = float4(unionPlane, 0.0);"
           "strokeParams = roundCapPos.xy; perPixelControl = roundCapPos.zw;\n";
}

const char* CircularArcRenderStep::fragmentCoverageSkSL() const {
    if (fNonAAFill) {
        return "float coverage = circleEdge.z == 0.0 ? circleEdge.y : 0.0;\n"
               "if (circleEdge.z != 0.0) {"
                   "float fn = circleEdge.x * (circleEdge.x - 2.0);"
                   "fn = circleEdge.y * circleEdge.y + fn;"
                   "coverage = 0.5 - fn / fwidth(fn);"
               "}\n"
               "outputCoverage = half4(coverage >= 0.5 ? 1.0 : 0.0);";
    }
    // The returned SkSL must write its coverage into a 'half4 outputCoverage' variable (defined in
    // the calling code) with the actual coverage splatted out into all four channels.
    return "outputCoverage = circular_arc_coverage_fn(jacobian, edgeDistances.xyz, "
           "xRadii.xyz, yRadii.xyz, edgeDistances.w, float4(strokeParams, perPixelControl));";
}

void CircularArcRenderStep::writeVertices(DrawWriter* writer,
                                          StorageContext* /*storageContext*/,
                                          const DrawParams& params,
                                          uint32_t ssboIndex) const {
    SkASSERT(params.geometry().isShape() && params.geometry().shape().isArc());

    DrawWriter::Instances instance{*writer, fVertexBuffer, fIndexBuffer,
                                  fNonAAFill ? kNonAAFillIndexCount : kVertexCount};
    auto vw = instance.append(1);

    const Shape& shape = params.geometry().shape();
    const SkArc& arc = shape.arc();

    SkPoint localCenter = arc.oval().center();
    float localOuterRadius = arc.oval().width() / 2;
    float localInnerRadius = 0.0f;

    // We know that we have a similarity matrix so this will transform radius to device space
    const Transform& transform = params.transform();
    float radius = localOuterRadius * transform.maxScaleFactor();
    if (fNonAAFill) {
        SkASSERT(shape.isCircle() && !shape.isAntiAlias() && !params.isStroke());
        const SkM44& m = transform.matrix();
        vw << localCenter << localOuterRadius << 0.f
           << radius << 0.f << 0.f
           << SkV3{0.f, 0.f, 0.f} << SkV3{0.f, 0.f, 0.f} << SkV3{0.f, 0.f, 0.f}
           << SkV2{0.f, 0.f} << SkV2{0.f, 0.f} << 0.f
           << params.order().depthAsFloat() << ssboIndex
           << m.rc(0,0) << m.rc(1,0) << m.rc(3,0)
           << m.rc(0,1) << m.rc(1,1) << m.rc(3,1)
           << m.rc(0,3) << m.rc(1,3) << m.rc(3,3);
        return;
    }
    bool isStroke = params.isStroke();

    float innerRadius = -SK_ScalarHalf;
    float outerRadius = radius;
    float halfWidth = 0;
    if (isStroke) {
        float localHalfWidth = params.strokeStyle().halfWidth();

        halfWidth = localHalfWidth * transform.maxScaleFactor();
        if (SkScalarNearlyZero(halfWidth)) {
            halfWidth = SK_ScalarHalf;
            // Need to map this back to local space
            localHalfWidth = halfWidth / transform.maxScaleFactor();
        }

        outerRadius += halfWidth;
        innerRadius = radius - halfWidth;
        localInnerRadius = localOuterRadius - localHalfWidth;
        localOuterRadius += localHalfWidth;
    }

    // The radii are outset for two reasons. First, it allows the shader to simply perform
    // simpler computation because the computed alpha is zero, rather than 50%, at the radius.
    // Second, the outer radius is used to compute the verts of the bounding box that is
    // rendered and the outset ensures the box will cover all partially covered by the circle.
    outerRadius += SK_ScalarHalf;
    innerRadius -= SK_ScalarHalf;

    // The shader operates in a space where the circle is translated to be centered at the
    // origin. Here we compute points on the unit circle at the starting and ending angles.
    SkV2 localPoints[3];
    float startAngleRadians = SkDegreesToRadians(arc.startAngle());
    float sweepAngleRadians = SkDegreesToRadians(arc.sweepAngle());
    localPoints[0].y = SkScalarSin(startAngleRadians);
    localPoints[0].x = SkScalarCos(startAngleRadians);
    SkScalar endAngle = startAngleRadians + sweepAngleRadians;
    localPoints[1].y = SkScalarSin(endAngle);
    localPoints[1].x = SkScalarCos(endAngle);
    localPoints[2] = {0, 0};

    // Adjust the start and end points based on the view matrix (to handle rotated arcs)
    SkV4 devPoints[3];
    transform.mapPoints(localPoints, devPoints, 3);
    // Translate the point relative to the transformed origin
    SkV2 startPoint = {devPoints[0].x - devPoints[2].x, devPoints[0].y - devPoints[2].y};
    SkV2 stopPoint = {devPoints[1].x - devPoints[2].x, devPoints[1].y - devPoints[2].y};
    startPoint = startPoint.normalize();
    stopPoint = stopPoint.normalize();

    // We know the matrix is a similarity here. Detect mirroring which will affect how we
    // should orient the clip planes for arcs.
    const SkM44& m = transform.matrix();
    auto upperLeftDet = m.rc(0,0) * m.rc(1,1) -
                        m.rc(0,1) * m.rc(1,0);
    if (upperLeftDet < 0) {
        std::swap(startPoint, stopPoint);
    }

    // Like a fill without useCenter, butt-cap stroke can be implemented by clipping against
    // radial lines. We treat round caps the same way, but track coverage of circles at the
    // center of the butts.
    // However, in both cases we have to be careful about the half-circle.
    // case. In that case the two radial lines are equal and so that edge gets clipped
    // twice. Since the shared edge goes through the center we fall back on the !useCenter
    // case.
    auto absSweep = SkScalarAbs(sweepAngleRadians);
    bool useCenter = (arc.isWedge() || isStroke) &&
                     !SkScalarNearlyEqual(absSweep, SK_ScalarPI);

    // This makes every point fully inside the plane.
    SkV3 geoClipPlane = {0.f, 0.f, 1.f};
    SkV3 clipPlane0;
    SkV3 clipPlane1;
    SkV2 roundCapPos0 = {0, 0};
    SkV2 roundCapPos1 = {0, 0};
    static constexpr float kIntersection_NoRoundCaps = 1;
    static constexpr float kIntersection_RoundCaps = 2;

    float roundCapRadius = 0;
    // Default to intersection and no round caps.
    float flags = kIntersection_NoRoundCaps;
    // Determine if we need round caps.
    if (isStroke &&
        params.strokeStyle().halfWidth() > 0 &&
        params.strokeStyle().cap() == SkPaint::kRound_Cap) {
        // Compute the cap center points in the normalized space.
        float midRadius = (innerRadius + outerRadius) / (2 * outerRadius);
        roundCapPos0 = startPoint * midRadius;
        roundCapPos1 = stopPoint * midRadius;
        flags = kIntersection_RoundCaps;
        // Compute the cap radius in the normalized space.
        roundCapRadius = (outerRadius - innerRadius) / (2 * outerRadius);
    }

    // a full circle has no angular or cap clipping.
    if (shape.isCircle()) {
        clipPlane0 = {0.f, 0.f, 1.f};
        clipPlane1 = {0.f, 0.f, 1.f};
        // reserve a distinct positive flag for the full-circle vertex grid.
        flags = 0.5f;
        roundCapRadius = 0.f;
    } else if (useCenter) {
        SkV2 norm0 = {startPoint.y, -startPoint.x};
        SkV2 norm1 = {stopPoint.y, -stopPoint.x};
        // This ensures that norm0 is always the clockwise plane, and norm1 is CCW.
        if (sweepAngleRadians < 0) {
            std::swap(norm0, norm1);
        }
        norm0 = -norm0;
        clipPlane0 = {norm0.x, norm0.y, 0.5f};
        clipPlane1 = {norm1.x, norm1.y, 0.5f};
        if (absSweep > SK_ScalarPI) {
            // Union
            flags = -flags;
        } else {
            // Intersection
            // Highly acute arc. We need to clip the vertices to the perpendicular half-plane.
            if (!isStroke && absSweep < 0.5f*SK_ScalarPI) {
                // We do this clipping in normalized space so use our original local points.
                // Should already be normalized since they're sin/cos.
                SkV2 localNorm0 = {localPoints[0].y, -localPoints[0].x};
                SkV2 localNorm1 = {localPoints[1].y, -localPoints[1].x};
                // This ensures that norm0 is always the clockwise plane, and norm1 is CCW.
                if (sweepAngleRadians < 0) {
                    std::swap(localNorm0, localNorm1);
                }
                // Negate norm0 and compute the perpendicular of the difference
                SkV2 clipNorm = {-localNorm0.y - localNorm1.y, localNorm1.x + localNorm0.x};
                clipNorm = clipNorm.normalize();
                // This should give us 1/2 pixel spacing from the half-plane
                // after transforming from normalized to local to device space.
                float dist = 0.5f / radius / transform.maxScaleFactor();
                geoClipPlane = {clipNorm.x, clipNorm.y, dist};
            }
        }
    } else {
        // We clip to a secant of the original circle, only one clip plane
        startPoint *= radius;
        stopPoint *= radius;
        SkV2 norm = {startPoint.y - stopPoint.y, stopPoint.x - startPoint.x};
        norm = norm.normalize();
        if (sweepAngleRadians > 0) {
            norm = -norm;
        }
        float d = -norm.dot(startPoint) + 0.5f;
        clipPlane0 = {norm.x, norm.y, d};
        clipPlane1 = {0.f, 0.f, 1.f}; // no clipping
    }

    if (isStroke && innerRadius < -SK_ScalarHalf) {
        // Reset the inner radius to render a filled arc instead of a stroked arc, as the stroke
        // width is greater than or equal to the oval's width.
        innerRadius = -SK_ScalarHalf;
        localInnerRadius = 0.f;
    }

    if (shape.isCircle()) {
        // the arc shader adds its AA offset along the normalized vertex direction.
        // make the ring geometry affine to the circleEdge coordinates before that offset.
        const float outerVertexLength = std::sqrt(1.f + kOctOffset * kOctOffset);
        const float innerVertexLength = std::sqrt(kCosPi8 * kCosPi8 + kSinPi8 * kSinPi8);
        const float scale = transform.maxScaleFactor();
        localOuterRadius = (outerRadius - SK_ScalarHalf / outerVertexLength) / scale;
        if (innerRadius > 0.f) {
            localInnerRadius = (innerRadius + SK_ScalarHalf / innerVertexLength) / scale;
        } else {
            innerRadius = -1.f;
            localInnerRadius = 0.f;
        }
    }

    // The inner radius in the vertex data must be specified in normalized space.
    innerRadius = innerRadius / outerRadius;

    vw << localCenter << localOuterRadius << localInnerRadius
       << outerRadius << innerRadius << flags
       << geoClipPlane << clipPlane0 << clipPlane1
       << roundCapPos0 << roundCapPos1 << roundCapRadius
       << params.order().depthAsFloat()
       << ssboIndex
       << m.rc(0,0) << m.rc(1,0) << m.rc(3,0)  // mat0
       << m.rc(0,1) << m.rc(1,1) << m.rc(3,1)  // mat1
       << m.rc(0,3) << m.rc(1,3) << m.rc(3,3); // mat2
}

void CircularArcRenderStep::writeUniformsAndTextures(const DrawParams&,
                                                     PipelineDataGatherer* gatherer) const {
    // All data is uploaded as instance attributes, so no uniforms are needed.
    SkDEBUGCODE(gatherer->checkRewind());
}

}  // namespace skgpu::graphite
