#ifndef PEACH_PAINT_SOFT_GLASS_H_
#define PEACH_PAINT_SOFT_GLASS_H_

#include "glass_material.h"

// the native corner field uses the same decoded ios sdf as the uikit material,
// and an anchored popover's arrow the same joined outline. active switch
// witness 5b53d04f6fb6, delivered input 41616ef3c11a; no material inputs change.
namespace peach_soft_glass {
constexpr const char* kProgram = R"softglass(

uniform shader bg;
uniform shader sharpBg;
uniform shader materialProbeBg;
uniform shader narrowBg;
uniform float2 iSize;
uniform float iRadius;
uniform float4 iCornerRadii;
uniform float4 iGlassColor;
uniform float4 iDarkGlassColor;
uniform float iBodyOpacity;
uniform float iThickness;
uniform float2 iLightDir;
uniform float iLightIntensity;
uniform float iAmbientStrength;
uniform float iInteractionIntensity;
uniform float iChromaticAberration;
uniform float iRefractionInset;
uniform float iLensStrength;
uniform float iRefractionExponent;
uniform float iMagnification;
uniform float2 iMagnifyCentre;
uniform float2 iScreenPixelPos;
uniform float2 iImgSize;
uniform float2 iLocalToPixelX;
uniform float2 iLocalToPixelY;
uniform float iPixelsPerPoint;
uniform float2 iVisibleMin;
uniform float2 iVisibleMax;
uniform float iVibrancy;
uniform float iCapturePadding;
uniform float iAdaptiveContrast;
uniform float iLightAppearance;
uniform float iMeasuredTransfer;
uniform float iEdgeAmbient;
uniform float4 iGlassColorDark;
uniform float4 iDarkGlassColorDark;
uniform float4 iSurfaceTint;
uniform float4 iBodyTint;
uniform float iHasSharedMaterialProbe;
uniform float2 iSharedMaterialProbeSize;
uniform float2 iBodyLift;
uniform float iVibrancyRec709;
uniform float4 iRimLighting;
uniform float iRimWidth;
uniform float4 iBevelShade;
uniform float iRimChroma;
uniform float2 iLobeBody;
uniform float2 iLobeEnd;
uniform float4 iLobeTop;
uniform float iContinuousCorners;
uniform float4 iContourRing;
uniform float iContourSlope;
uniform float2 iContourKnee;
uniform float4 iContourHighlight;
uniform float2 iContourHighlightAxis;
uniform float2 iRefractionSampleOffset;
uniform float4 iLensOptics;
uniform float iReflectionPersistence;
uniform float iReflectionDirection;
uniform float iReflectionOpacity;
uniform float iDarkContextLean;
uniform float iDetailLift;
uniform float3 iTintBody;
uniform float3 iAccessLight;
uniform float3 iAccessDark;
uniform float iAccessBody;
uniform float2 iBodyLiftOutside;
uniform float4 iBodyLiftExcludedRect;
uniform float iBodyLiftExcludedRadius;
uniform float2 iBodyLiftExcludedScale;
uniform float3 iRimFold;
uniform float2 iBodyLiftChroma;
uniform float4 iBodyCurve;
uniform float2 iBodyCurveChroma;
uniform float4 iBodyCurveRim;
uniform float4 iBodyCurveRimShape;
uniform float4 iBodyCurveRimRamp;
uniform float4 iBodyCurveRimWrap;
uniform float2 iRefractionAnisotropy;
uniform float iRefractionZone;
uniform float iRefractionSharpShare;
uniform float4 iSoftFold;
uniform float4 iTintShade;
uniform float iMergeCount;
uniform float iMergeSpacing;
uniform float4 iMergeRect[8];
uniform float4 iMergeInfo[8];
uniform float4 iMergeContour[3];
uniform float4 iArrowBase;
uniform float4 iArrowProfile;


float cornerRadiusAt(float2 p) {
  return p.x < 0.0 ? (p.y < 0.0 ? iCornerRadii.x : iCornerRadii.w)
    : (p.y < 0.0 ? iCornerRadii.y : iCornerRadii.z);
}

)softglass"
// the continuous outline, joined to its popover arrow when the glass has one
R"softglass(
float3 glassShape(float2 p, float2 halfSize) {
  float r = cornerRadiusAt(p);
  return iArrowProfile.x > 0.0
      ? popoverShapeSdf(p, halfSize, r, iArrowBase, iArrowProfile)
      : continuousShapeSdf(p, halfSize, r);
}


const float LIQUID_GLASS_DEFAULT_EDGE_AMBIENT = 0.1;
float liquidGlassEdgeFade(float progress) {
return 1.0 - smoothstep(0.0, 0.65, progress);
}
float liquidGlassLightAxisAlignment(float2 lightSign) {
return abs(abs(lightSign.x) - abs(lightSign.y));
}
float liquidGlassEdgeAmbient(float2 surfaceNormal, float2 lightDir, float edgeAmbient) {
float2 lightAxis = lightDir / max(length(lightDir), 0.0001);
float2 lightSign = lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float parallel = 1.0 - abs(dot(surfaceNormal, lightAxis));
return edgeAmbient * mix(1.0, parallel, liquidGlassLightAxisAlignment(lightSign));
}
float2 liquidGlassEdgeHighlights(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir
) {
float2 uv = clamp(localCoord / size, float2(0.0), float2(1.0));
float2 lightCorner = step(float2(0.0), lightDir);
float2 lightSign =
lightDir / max(max(abs(lightDir.x), abs(lightDir.y)), 0.0001);
float2 cornerProgress = mix(uv, float2(1.0) - uv, lightCorner);
float2 keyProgress = cornerProgress * abs(lightSign);
float axisAligned = liquidGlassLightAxisAlignment(lightSign);
float facingStart = mix(0.15, 0.58, axisAligned);
float facingEnd = mix(0.65, 1.0, axisAligned);
float2 keyFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
surfaceNormal * lightSign
);
float2 kickFacing = smoothstep(
float2(facingStart),
float2(facingEnd),
-surfaceNormal * lightSign
);
float keyHighlight = max(
keyFacing.y * liquidGlassEdgeFade(keyProgress.x),
keyFacing.x * liquidGlassEdgeFade(keyProgress.y)
);
float2 kickProgress = (float2(1.0) - cornerProgress) * abs(lightSign);
float kickHighlight = max(
kickFacing.y * liquidGlassEdgeFade(kickProgress.x),
kickFacing.x * liquidGlassEdgeFade(kickProgress.y)
);
return float2(keyHighlight, kickHighlight);
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float keyIntensity,
float kickIntensity,
float edgeAmbient
) {
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * keyIntensity + highlights.y * kickIntensity;
}
float liquidGlassRimBrightness(
float2 surfaceNormal,
float2 localCoord,
float2 size,
float2 lightDir,
float lightIntensity,
float edgeAmbient
) {
float2 highlights = liquidGlassEdgeHighlights(surfaceNormal, localCoord, size, lightDir);
return liquidGlassEdgeAmbient(surfaceNormal, lightDir, edgeAmbient) +
highlights.x * lightIntensity + highlights.y * lightIntensity * 0.3;
}
float liquidGlassClearRimOpacity(
float distanceFromEdge, float pixelWidth, float lightAppearance
) {
float distance = clamp(distanceFromEdge, 0.0, 1.0);
float coverage = clamp((1.0 - distanceFromEdge) / pixelWidth + 0.5, 0.0, 1.0);
return mix(0.145, 0.64, lightAppearance) * (1.0 - 0.7 * distance) * coverage;
}
float liquidGlassBorderMask(float distanceFromEdge, float pixelWidth) {
return 1.0 - smoothstep(
0.0,
2.0 * pixelWidth,
distanceFromEdge - 1.35 * pixelWidth
);
}


float2 liquidGlassRRectNormal(float2 p, float2 halfSize, float r) {
  float2 q = abs(p) - halfSize + float2(r);
  float2 s = float2(p.x < 0.0 ? -1.0 : 1.0, p.y < 0.0 ? -1.0 : 1.0);
  float2 o = max(q, 0.0);
  float l = length(o);
  if (l > 0.0001) return s * o / l;
  return q.x > q.y ? float2(s.x, 0.0) : float2(0.0, s.y);
}

)softglass"
// one step of a container's union: fold a surface's distance and normal into
// the union so far, blending against the union's own normal. every member
// folds the same surfaces in the same order, so neighbours agree on the union
// where their pixels meet. a surface that swallows the union replaces it, and
// the union is this member's own shape again only when this member did.
R"softglass(
void liquidGlassMergeFold(inout float acc, inout float2 gradient, inout bool started,
    inout bool merged, float d, float2 n, bool own) {
  if (!started) {
    acc = d;
    gradient = n;
    started = true;
    merged = !own;
    return;
  }
  float2 unionNormal = gradient / max(length(gradient), 0.0001);
  float blend = iMergeSpacing * (1.0 - dot(unionNormal, n)) * 0.5;
  float t = clamp(0.5 + 0.5 * (d - acc) / max(blend, 0.0001), 0.0, 1.0);
  if (t <= 0.0) {
    acc = d;
    gradient = n;
    merged = !own;
  } else if (t < 1.0) {
    acc = mix(d, acc, t) - blend * t * (1.0 - t);
    gradient = mix(n, gradient, t);
    merged = true;
  }
}

half liquidGlassMergeContour(float dist, float2 normal) {
  float cover = 1.0;
  for (int i = 0; i < 3; i++) {
    float4 contour = iMergeContour[i];
    float grow = contour.z * abs(normal.x) + contour.w * abs(normal.y);
    float shade = 1.0 / (1.0 + exp(-1.702 * (grow - dist) / max(contour.y, 0.001)));
    cover *= 1.0 - contour.x * shade;
  }
  return half(1.0 - cover);
}


half3 sampleBackdrop(float2 sampleCoord) {
  float2 outsideVec = max(max(iVisibleMin - sampleCoord, sampleCoord - iVisibleMax), float2(0.0));
  float outsideDist = length(outsideVec);
  half3 sampled = bg.eval(sampleCoord).rgb;
  if (outsideDist <= 0.0) {
    return sampled;
  }

  float outsideWeight = 1.0 - smoothstep(0.0, max(iCapturePadding, 1.0), outsideDist) * 0.65;
  half3 clamped = bg.eval(clamp(sampleCoord, iVisibleMin, iVisibleMax)).rgb;
  return mix(clamped, sampled, half(outsideWeight));
}

half3 contourPage(float2 pixelCoord, float outside, float2 p, float2 halfSize) {
  float2 corner = halfSize - float2(cornerRadiusAt(p));
  float2 toEdge = p - clamp(p, -corner, corner);
  float2 normal = length(toEdge) > 0.001 ? normalize(toEdge) : float2(0.0);
  if (iContinuousCorners > 0.5 || iArrowProfile.x > 0.0) normal = glassShape(p, halfSize).yz;
  half3 page = sharpBg.eval(pixelCoord).rgb;
  if (iContourHighlight.x > 0.0) {
    float width = max(abs(normal.x) + abs(normal.y), 0.001);
    float coverage = clamp(0.5 - outside / width, 0.0, 1.0);
    float height = iContourHighlight.x * iPixelsPerPoint;
    float weight = (1.0 - coverage) * clamp((height - outside) / width + 0.5, 0.0, 1.0);
    float direction = dot(iContourHighlightAxis, normal);
    float inverseSpread = 1.0 / max(1.0 - iContourHighlight.y, 0.000001);
    float key = clamp((direction - iContourHighlight.y) * inverseSpread, 0.0, 1.0) * weight;
    float fill = clamp((-direction - iContourHighlight.y) * inverseSpread, 0.0, 1.0) * weight;
    float highlight = key / (1.0 + iContourHighlight.w * (1.0 - key)) +
        fill / (1.0 + iContourHighlight.w * (1.0 - fill));
    return (half(iContourHighlight.z * highlight) * (half3(3.0) - half(2.0) * page) + half(1.0)) * page;
  }
  float endWeight = pow(abs(halfSize.x >= halfSize.y ? normal.x : normal.y), 8.0);
  float2 rows = mix(iContourRing.zw, iContourRing.xy, endWeight);
  float depth = outside < 1.5
      ? mix(rows.x, rows.y, clamp(outside - 0.5, 0.0, 1.0))
      : rows.y * (1.0 - clamp((outside - 1.5) / 0.7, 0.0, 1.0));
  half knee = half(iContourKnee.y) *
      max(dot(page, half3(0.2126, 0.7152, 0.0722)) - half(iContourKnee.x), half(0.0));
  half3 ring = (half(iContourSlope) * page - knee) * page;
  if (iGlassColor.a == 1.0 && iLightAppearance > 0.0) {
    half L = dot(page, half3(0.299, 0.587, 0.114));
    ring = mix(half3(iGlassColor.rgb), half3(iTintShade.y), half(iContourSlope) * (1.0 - L)) *
      half(1.0 - 0.28 * (1.0 - mix(0.88, 0.55, endWeight) * pow(float(L), 1.5)));
  }
  return mix(page, ring, half(depth));
}


half4 liquidGlassBackdropScheme(
  float2 size,
  float2 screenPixelPos,
  float2 localToPixelX,
  float2 localToPixelY,
  float lightAppearance
) {
  half3 surfaceTotal = half3(0.0);
  for (int sy = 0; sy < 3; sy++) {
    for (int sx = 0; sx < 3; sx++) {
      float2 grid = float2(float(sx), float(sy)) * 0.3183 + float2(0.1147, 0.2371);
      float2 local = fract(grid) * size;
      if (iHasSharedMaterialProbe > 0.5) {
        surfaceTotal += materialProbeBg.eval(
          fract(grid) * iSharedMaterialProbeSize
        ).rgb;
      } else {
        surfaceTotal += sampleBackdrop(
          screenPixelPos + local.x * localToPixelX + local.y * localToPixelY
        );
      }
    }
  }
  half3 mean = surfaceTotal * half(1.0 / 9.0);
  return half4(mean, half(1.0));
}


half4 main(float2 fragCoord) {
  float2 halfSize = iSize * 0.5;
  float2 localCoord = fragCoord;
  bool contourRing = iContourRing.x > 0.0 || iContourHighlight.x > 0.0;

  float cornerR = cornerRadiusAt(localCoord - halfSize);
  float2 q = abs(localCoord - halfSize) - halfSize + float2(cornerR);
  float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - cornerR;
  float3 continuousShape = float3(dist, 0, 0);
  if (iContinuousCorners > 0.5 || iArrowProfile.x > 0.0) {
    continuousShape = glassShape(localCoord - halfSize, halfSize);
    dist = continuousShape.x;
  }

  float2 mergeNormal = float2(0.0);
  bool merged = false;
  if (iMergeCount > 0.0) {
)softglass"
    // ownership uses the same field for this shape and its peers.
R"softglass(
    float ownDist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - cornerR;
    float2 ownNormal = liquidGlassRRectNormal(localCoord - halfSize, halfSize, cornerR);
    float2 mergeGradient = float2(0.0);
    bool started = false;
    bool ownFolded = false;
    for (int i = 0; i < 8; i++) {
      if (float(i) >= iMergeCount) break;
      if (!ownFolded && iMergeInfo[i].y < 0.5) {
        liquidGlassMergeFold(dist, mergeGradient, started, merged, ownDist, ownNormal, true);
        ownFolded = true;
      }
      float2 memberP = localCoord - iMergeRect[i].xy;
      float memberRadius = iMergeInfo[i].x;
      float2 memberQ = abs(memberP) - iMergeRect[i].zw + float2(memberRadius);
      float memberDist = length(max(memberQ, 0.0)) + min(max(memberQ.x, memberQ.y), 0.0) -
          memberRadius;
      if (iMergeInfo[i].z < 0.5 &&
          (memberDist < ownDist || (memberDist == ownDist && iMergeInfo[i].y > 0.5))) {
        return half4(0.0);
      }
      float2 memberNormal =
          liquidGlassRRectNormal(memberP, iMergeRect[i].zw, memberRadius);
      liquidGlassMergeFold(dist, mergeGradient, started, merged, memberDist, memberNormal,
          false);
    }
    if (!ownFolded) {
      liquidGlassMergeFold(dist, mergeGradient, started, merged, ownDist, ownNormal, true);
    }
    mergeNormal = ownNormal;
    float gradientLength = length(mergeGradient);
    if (merged && gradientLength > 0.0001) {
      mergeNormal = mergeGradient / gradientLength;
      dist /= max(gradientLength, 0.05);
    }
  }

  float pixelWidth = 1.0 / max(iPixelsPerPoint, 0.001);
  float mask = 1.0 - smoothstep(-pixelWidth, pixelWidth, dist);
  if (mask <= 0.0) {
    if (iMergeCount > 0.0) return half4(0.0, 0.0, 0.0, liquidGlassMergeContour(dist, mergeNormal));
    if (!contourRing || dist >= 2.2 * pixelWidth) return half4(0.0);
    return half4(contourPage(
      iScreenPixelPos + fragCoord.x * iLocalToPixelX + fragCoord.y * iLocalToPixelY,
      dist / pixelWidth, localCoord - halfSize, halfSize), 1.0);
  }

  float2 innerHalfSize = halfSize - float2(cornerR);
  float2 p = localCoord - halfSize;
  float2 closest = clamp(p, -innerHalfSize, innerHalfSize);
  float2 toEdge = p - closest;
  float edgeLen = length(toEdge);
  float2 surfaceNormal = (edgeLen > 0.001) ? normalize(toEdge) : float2(0.0);
  if (iContinuousCorners > 0.5 || iArrowProfile.x > 0.0) surfaceNormal = continuousShape.yz;
  if (merged) {
    edgeLen = 1.0;
    surfaceNormal = mergeNormal;
  }

  half4 surfaceProbe = liquidGlassBackdropScheme(
    iSize,
    iScreenPixelPos,
    iLocalToPixelX,
    iLocalToPixelY,
    iLightAppearance
  );
  float lightScheme = iLightAppearance;
  float lightMaterial = iAdaptiveContrast * iMeasuredTransfer * lightScheme;
  float lightSurface = lightMaterial * smoothstep(
    0.65,
    0.9,
    float(max(max(surfaceProbe.r, surfaceProbe.g), surfaceProbe.b))
  );

  float distFromEdge = abs(dist);
  float edgeZone = max(min(iRefractionInset, min(iSize.x, iSize.y) * iSoftFold.w), pixelWidth);
  float edgeProgress = clamp(distFromEdge / edgeZone, 0.0, 1.0);
  float visibleFoldZone = min(edgeZone, min(iSize.x, iSize.y) *
    mix(0.25, 0.60, iBodyTint.a * (1.0 - iAdaptiveContrast)));
  float visibleFoldProgress = clamp(distFromEdge / visibleFoldZone, 0.0, 1.0);
  float edgeInfluence = 1.0 - smoothstep(0.65, 1.0, visibleFoldProgress);
  float strength = iInteractionIntensity * iLensStrength;

  float2 pixelCoord =
      iScreenPixelPos + fragCoord.x * iLocalToPixelX + fragCoord.y * iLocalToPixelY;
  float foldReach = min(min(iSize.x, iSize.y) * strength, iSoftFold.z);
  float foldOffset = foldReach * pow(1.0 - edgeProgress, max(iRefractionExponent, 0.25031));
)softglass"
  // a thick lens scales the page under its body about the shape's center (1.0
  // is a flat pane), a merged surface's as a whole. the fold bends that same
  // scaled map, so where the fold gives way to the body the page carries on
  // without a seam.
R"softglass(
  float2 magnifyShift = (localCoord - iMagnifyCentre) * (1.0 - 1.0 / max(iMagnification, 0.01));
  float2 foldedPixel = pixelCoord -
      ((surfaceNormal.x * foldOffset + magnifyShift.x) * iLocalToPixelX +
       (surfaceNormal.y * foldOffset + magnifyShift.y) * iLocalToPixelY);
  float chromaticReach = iChromaticAberration * 0.25 * edgeInfluence *
      smoothstep(0.50317, 2.0, distFromEdge);
  float2 chromShift =
      surfaceNormal.x * chromaticReach * iLocalToPixelX +
      surfaceNormal.y * chromaticReach * iLocalToPixelY;

  half3 foldColor = half3(
    sampleBackdrop(foldedPixel - chromShift).r,
    sampleBackdrop(foldedPixel).g,
    sampleBackdrop(foldedPixel + chromShift).b
  );
  if (foldReach < 0.0 && distFromEdge < 6.5) {
    half3 sharpFold = half3(
      sharpBg.eval(foldedPixel - chromShift).r,
      sharpBg.eval(foldedPixel).g,
      sharpBg.eval(foldedPixel + chromShift).b
    );
    foldColor = mix(sharpFold, foldColor, half(smoothstep(3.5, 6.5, distFromEdge)));
  }
  float directRefraction =
      1.0 - smoothstep(visibleFoldZone, visibleFoldZone + 2.0, distFromEdge);
  float2 directPixel = pixelCoord -
      ((surfaceNormal.x * directRefraction + magnifyShift.x) * iLocalToPixelX +
       (surfaceNormal.y * directRefraction + magnifyShift.y) * iLocalToPixelY);
  float2 narrowX = 0.4465 * iPixelsPerPoint * normalize(iLocalToPixelX);
  float2 narrowY = 0.4465 * iPixelsPerPoint * normalize(iLocalToPixelY);
  half3 sharpDirect = half3(0.0);
  half3 sharpFolded = half3(0.0);
  bool foldShare = foldReach > 0.0 && edgeInfluence > 0.0;
  for (int ny = -1; ny <= 1; ny++) {
    for (int nx = -1; nx <= 1; nx++) {
      half nw = (nx == 0 ? half(0.292) : half(0.354)) *
        (ny == 0 ? half(0.292) : half(0.354));
      float2 tap = float(nx) * narrowX + float(ny) * narrowY;
      sharpDirect += nw * narrowBg.eval(directPixel + tap).rgb;
      if (foldShare) sharpFolded += nw * narrowBg.eval(foldedPixel + tap).rgb;
    }
  }
  float rimFrost = smoothstep(0.0, 3.0, distFromEdge);
  float directBlur = mix(half(1.0), half(1.0 - iTintBody.x), half(rimFrost));
  half3 wideDirect = sampleBackdrop(directPixel);
  half3 directColor = mix(sharpDirect, wideDirect, half(directBlur));
  if (foldShare) foldColor = mix(sharpFolded, foldColor,
      half(mix(1.0, 1.0 - max(iTintBody.x, iSoftFold.y), rimFrost)));
  float edgePin = 1.0 - smoothstep(0.0, 2.031, distFromEdge);
  half foldMix = half(
    edgeInfluence * mix(clamp(iThickness, 0.0, 1.0), 1.0, edgePin) * iSoftFold.x *
      smoothstep(20.0, 30.0, min(iSize.x, iSize.y))
  );
  half3 bgColor = mix(directColor, foldColor, foldMix);
  
  float rimBrightness = liquidGlassRimBrightness(
    surfaceNormal,
    localCoord,
    iSize,
    iLightDir,
    iLightIntensity,
    iEdgeAmbient
  );

  float borderMask = liquidGlassBorderMask(distFromEdge, pixelWidth);
  float regularRimMask =
      1.0 - smoothstep(0.0, 3.4 * pixelWidth, distFromEdge - 0.6 * pixelWidth);
  float configuredRimMask = 1.0 - smoothstep(
    0.0, max(iRimWidth, pixelWidth), distFromEdge - 0.6 * pixelWidth
  );
  float clearRimMask = mix(borderMask, configuredRimMask, step(0.001, iRimWidth));
  float rimMask = mix(clearRimMask, regularRimMask, iAdaptiveContrast);
  float bevelBrightness = mix(rimBrightness, iEdgeAmbient, iAdaptiveContrast);
  float directionalBrightness = liquidGlassRimBrightness(
    surfaceNormal, localCoord, iSize, iLightDir,
    iRimLighting.y, iRimLighting.z, iRimLighting.x
  );
  half3 rimColor = half3(1.0) * half(mix(
    bevelBrightness, directionalBrightness, iRimLighting.w
  ));

  float schemeMix = lightScheme;
  half3 tintRgb = mix(half3(iGlassColorDark.rgb), half3(iGlassColor.rgb), half(schemeMix));
  float tintA = mix(iGlassColorDark.a, iGlassColor.a, schemeMix);
  half3 darkTintRgb =
      mix(half3(iDarkGlassColorDark.rgb), half3(iDarkGlassColor.rgb), half(schemeMix));
  float darkTintA = mix(iDarkGlassColorDark.a, iDarkGlassColor.a, schemeMix);
  const half3 LUMA = half3(0.299, 0.587, 0.114);
  const half3 LUMA709 = half3(0.2126, 0.7152, 0.0722);
  half backdropLuma = dot(bgColor, LUMA);
  float brightBackdrop = smoothstep(0.82, 0.98, float(backdropLuma)) * iAdaptiveContrast;
  half3 finalColor = bgColor;
  finalColor = mix(finalColor, darkTintRgb, half(darkTintA * iBodyOpacity * 0.5));
  finalColor = mix(finalColor, tintRgb, half(tintA * iBodyOpacity));
  float2 shade = mix(iTintShade.zw, iTintShade.xy, lightScheme);
  half below = max(half(1.0) - backdropLuma, half(0.0));
  finalColor = clamp(mix(finalColor, half3(shade.y), half(shade.x) * mix(half(1.0) - pow(below, half(1.5)), below, half(lightScheme))), half3(0.0), half3(1.0));
  half3 bgChroma = bgColor - half3(dot(bgColor, LUMA709));
  half wideLuma = dot(wideDirect, LUMA709);
  half chromaExcess = max(
    length(bgChroma) - length(wideDirect - half3(wideLuma)),
    half(0.0)
  ) * mix(
    max(half(1.0) - half(2.0) * wideLuma, half(0.0)) / half(0.12),
    max(half(2.0) * wideLuma - half(1.0), half(0.0)) / half(0.15),
    half(lightScheme)
  );
  bgColor -= bgChroma * (half(1.0) - half(1.0) / (half(1.0) + chromaExcess * chromaExcess));
  half luma = dot(finalColor, mix(LUMA, half3(0.2126, 0.7152, 0.0722), half(iVibrancyRec709)));
  finalColor = mix(half3(luma), finalColor, half(iVibrancy));
  half darkLuma = dot(bgColor, LUMA709);
  half darkSurfaceLuma = darkLuma;
  if (iDarkContextLean > 0.0) {
    half3 leanTotal = half3(0.0);
    for (int sy = 0; sy < 3; sy++) {
      for (int sx = 0; sx < 3; sx++) {
        float2 leanLocal =
          fract(float2(float(sx), float(sy)) * 0.3183 + float2(0.1147, 0.2371)) * iSize;
        leanTotal += sampleBackdrop(
          iScreenPixelPos + leanLocal.x * iLocalToPixelX + leanLocal.y * iLocalToPixelY
        );
      }
    }
    darkSurfaceLuma = dot(leanTotal * half(1.0 / 9.0), LUMA709);
  }
  half lightLuma = darkLuma;
  half lightCurveIn =
    lightLuma + half(iDarkContextLean) * (half(1.0) - half(foldMix)) *
    max(half(0.0), darkSurfaceLuma - lightLuma) *
    half(smoothstep(
      0.08, 0.2,
      max(max(bgColor.r, bgColor.g), bgColor.b) - min(min(bgColor.r, bgColor.g), bgColor.b)
    ));
  half lightLevel =
    half(0.5199) + lightCurveIn * (half(0.4992) - half(0.0266) * lightCurveIn);
  half lightChromaGain = half(0.96) - half(0.04) * lightLuma;
  float2 liftHoleScale = max(iBodyLiftExcludedScale, float2(0.001));
  float2 liftHoleQ =
    abs(localCoord - iBodyLiftExcludedRect.xy) / liftHoleScale -
    iBodyLiftExcludedRect.zw + float2(iBodyLiftExcludedRadius);
  float liftHoleDist =
    (length(max(liftHoleQ, 0.0)) + min(max(liftHoleQ.x, liftHoleQ.y), 0.0) -
     iBodyLiftExcludedRadius) * min(liftHoleScale.x, liftHoleScale.y);
  float liftHoleMask = smoothstep(-pixelWidth, pixelWidth, liftHoleDist);
  half2 bodyLift = half2(iBodyLift + iBodyLiftOutside * liftHoleMask);
  half2 bodyLiftChroma = half2(1.0) + half2(iBodyLiftChroma * liftHoleMask);
  half3 lightBody = clamp(
    half3(lightLevel + bodyLift.x) +
      (bgColor - half3(lightLuma)) * lightChromaGain * bodyLiftChroma.x,
    half3(0.0),
    half3(1.0)
  );
  lightBody = clamp(
    lightBody +
      half(
        0.01294 * (1.0 - exp(-float(lightLuma) / 0.2)) *
          (1.0 - smoothstep(0.9, 1.0, float(lightLuma))) *
          smoothstep(62.0, 108.0, min(iSize.x, iSize.y)) *
          smoothstep(0.5, 1.0, lightScheme)
      ),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, lightBody, half(lightMaterial));
  half darkCurveIn =
    darkLuma - half(iDarkContextLean) * (half(1.0) - half(foldMix)) *
    max(half(0.0), darkLuma - darkSurfaceLuma) *
    half(smoothstep(
      0.08, 0.2,
      max(max(bgColor.r, bgColor.g), bgColor.b) - min(min(bgColor.r, bgColor.g), bgColor.b)
    ));
  half unresolvedBackdropContrast = abs(dot(sharpDirect, LUMA709) - darkLuma);
  finalColor = clamp(
    finalColor + half3(half(iDetailLift * lightMaterial) * unresolvedBackdropContrast),
    half3(0.0),
    half3(1.0)
  );
  half regularDarkTarget =
    half(0.1275) +
      darkCurveIn * half(0.9936) -
      darkCurveIn * darkCurveIn * half(0.3994) -
      (mix(half(0.16),half(0.06),smoothstep(half(0.55),half(0.75),darkLuma))+
       half(0.3)*smoothstep(half(0.12),half(0.3),length(sharpDirect-half3(dot(sharpDirect,LUMA))))*
       (half(1.0)-smoothstep(half(0.4),half(0.7),dot(wideDirect,LUMA))))*unresolvedBackdropContrast;
  half darkTarget = clamp(regularDarkTarget, half(0.0), half(1.0));
  darkTarget -= half(0.2471) *
    half(smoothstep(62.0, 108.0, min(iSize.x, iSize.y))) *
    darkCurveIn * darkCurveIn;
  darkTarget -= half(0.09) *
    half(smoothstep(62.0, 108.0, min(iSize.x, iSize.y))) * darkCurveIn *
    pow(max(half(1.0) - darkCurveIn, half(0.0)), half(3.5));
  half foldChromaRetention = min(half(2.5 * iChromaticAberration), half(0.35));
  half darkChromaGain = half(1.3) - half(0.4) * darkLuma;
  half3 wideChroma = wideDirect - half3(dot(wideDirect, LUMA709));
  half3 sharpChroma = sharpDirect - half3(dot(sharpDirect, LUMA709));
  half sharpChromaMag = length(sharpChroma);
  half3 detailChroma = sharpChroma *
    (max(sharpChromaMag - length(wideChroma) - half(0.06), half(0.0)) /
      max(sharpChromaMag, half(0.001)));
  half3 darkBody = clamp(
    half3(darkTarget + bodyLift.y) +
      (bgColor - half3(darkLuma)) * darkChromaGain * bodyLiftChroma.y +
      foldChromaRetention * foldMix * (bgColor - half3(darkLuma) - wideChroma) +
      half(1.0 - directBlur) * (half(1.0) - foldMix) *
        half(0.9) * clamp((dot(wideDirect, LUMA) - half(0.45)) / half(0.43), half(0.0), half(1.0)) *
        detailChroma,
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(
    finalColor,
    darkBody,
    half(iAdaptiveContrast * iMeasuredTransfer * (1.0 - lightScheme))
  );
  half tintPivot = mix(half(0.176), half(0.965), half(lightScheme));
  half tintGain = mix(half(iTintBody.z), half(iTintBody.y), half(lightScheme));
  finalColor = clamp(
    half3(tintPivot) + (finalColor - half3(tintPivot)) * tintGain,
    half3(0.0),
    half3(1.0)
  );
  half clearLuma = dot(bgColor, half3(0.2126, 0.7152, 0.0722));
  half3 clearBody = clamp(
    half3(clearLuma * half(0.954) + half(0.1255)) + (bgColor - half3(clearLuma)) * half(1.06),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, clearBody, half(iMeasuredTransfer * (1.0 - iAdaptiveContrast)));
  half3 accessCurve = half3(mix(iAccessDark, iAccessLight, lightScheme));
  half accessLevel = accessCurve.x + clearLuma * (accessCurve.y + clearLuma * accessCurve.z);
  finalColor = mix(
    finalColor,
    clamp(
      half3(accessLevel) + (bgColor - half3(clearLuma)) * max(accessCurve.y, half(0.0)),
      half3(0.0),
      half3(1.0)
    ),
    half(iAccessBody)
  );
  half tintedFrom = dot(finalColor, half3(0.2126, 0.7152, 0.0722));
  half3 tintedColor = clamp(
    half3(iSurfaceTint.rgb) +
      (tintedFrom - half(mix(0.145, 1.0, lightScheme))) *
      half(mix(0.2111, 0.2473, lightScheme)),
    half3(0.0),
    half3(1.0)
  );
  finalColor = mix(finalColor, tintedColor, half(iSurfaceTint.a * (1.0 - iBodyTint.a)));
)softglass"
  // an opaque swiftui tint shows at its own colour, moved by the refracted
  // backdrop's luma and shaded over a dark one (glass-tint, ios 27: systemRed
  // on .clear reads 234 to 255 red over saturated bands, never absorbed)
R"softglass(
  if (iBodyTint.a >= 1.0) {
    float swiftTintLight = mix(
      max(lightScheme, 0.25 * smoothstep(0.70, 0.90, float(backdropLuma))),
      1.0,
      1.0 - iAdaptiveContrast
    );
    half3 swiftTintColor = clamp(
      half3(iBodyTint.rgb) +
        (tintedFrom - half(mix(0.145, 1.0, swiftTintLight))) *
        half(mix(0.2111, 0.2473, swiftTintLight)),
      half3(0.0),
      half3(1.0)
    );
    float shadeDepth = clamp((0.55 - float(backdropLuma)) / 0.55, 0.0, 1.0) *
      (1.0 - iAdaptiveContrast + iAdaptiveContrast * lightScheme * 0.65);
    swiftTintColor *= half(1.0 - 0.10 * shadeDepth);
    half peak = max(max(swiftTintColor.r, swiftTintColor.g), swiftTintColor.b);
    finalColor = mix(swiftTintColor, half3(peak, peak, peak), half(0.14 * shadeDepth));
  } else if (iBodyTint.a > 0.0) {
    half maxT = max(max(half(iBodyTint.r), half(iBodyTint.g)), half(iBodyTint.b));
    if (maxT > half(0.001)) {
      half3 relT = half3(iBodyTint.rgb) / maxT;
      half isRed = half(iBodyTint.r > iBodyTint.b ? 1.0 : 0.0);
      half clearBlackPeak = mix(half(115.0 / 255.0), half(147.0 / 255.0), isRed);
      half blackPeak = mix(clearBlackPeak, mix(half(155.0 / 255.0), half(173.0 / 255.0), isRed), half(iAdaptiveContrast));
      half3 tLin = pow(half3(iBodyTint.rgb), half3(2.2));
      half3 targetBlack = blackPeak * tLin;
      half3 targetWhite = pow(half3(iBodyTint.rgb), half3(1.6)) * half(0.80);
      half3 targetA1 = mix(targetBlack, targetWhite, half(backdropLuma));
      half slope = half(1.25 + 0.5 * (1.0 - float(backdropLuma)));
      half3 absorption = pow(half3(1.0) - relT, half3(1.2)) * slope;
      half a = half(iBodyTint.a);
      half3 baseA0 = finalColor * half(0.80);
      half3 transmitted = max(half3(0.0), baseA0 * (half3(1.0) - absorption * a));
      half3 reflected = (targetA1 - baseA0 * max(half3(0.0), half3(1.0) - absorption)) * a * relT;
      half darkBlend = smoothstep(half(0.20), half(0.0), half(backdropLuma));
      half3 darkResult = targetBlack * half(pow(float(a), 1.25));
      if (iAdaptiveContrast > 0.5) {
        half3 regAmbientBody = isRed > 0.5 ? half3(105.0 / 255.0, 55.0 / 255.0, 54.0 / 255.0) : half3(49.0 / 255.0, 73.0 / 255.0, 101.0 / 255.0);
        darkResult = mix(regAmbientBody, darkResult, a);
      }
      half3 tintedResult = mix(transmitted + max(half3(0.0), reflected), darkResult, darkBlend);
      finalColor = clamp(tintedResult, half3(0.0), half3(1.0));
    }
  }
  half3 clearSurfaceColor = finalColor;
  float rimDarkGain = mix(0.5, 1.2, iAdaptiveContrast);
  float3 rimBase = mix(
    float3(1.0 - brightBackdrop * 0.72),
    1.0 - iBevelShade.z * mix(float3(dot(finalColor, LUMA)), float3(iTintShade.x > 0.0 ? tintRgb : finalColor), iBevelShade.w),
    step(0.001, abs(iBevelShade.z))
  );
  float measuredBevel = mix(
    1.0 - clamp((distFromEdge - 0.5 * pixelWidth) / (3.2 * pixelWidth), 0.0, 1.0),
    exp(-distFromEdge / 1.8),
    iBevelShade.x
  );
  rimBase *= 1.0 + iRimChroma * float3(finalColor - half3(dot(finalColor, LUMA709)));
  finalColor +=
      rimColor * half(mix(rimMask, measuredBevel, step(0.001, iBevelShade.x))) *
      half(mix(rimDarkGain, 1.35, lightSurface)) * half3(rimBase);
  float2 shadeNormal = edgeLen > 0.001
      ? surfaceNormal
      : (q.x > q.y ? float2(sign(p.x), 0.0) : float2(0.0, sign(p.y)));
  float sideShade = shadeNormal.x * shadeNormal.x *
    (1.0 - smoothstep(iLobeEnd.x, iLobeEnd.y, distFromEdge));
  finalColor -= half(iBevelShade.y * (
    max(-shadeNormal.y, 0.0) *
      smoothstep(iLobeTop.x, iLobeTop.y, distFromEdge) * (1.0 - smoothstep(iLobeTop.z, iLobeTop.w, distFromEdge)) +
    iLobeBody.y * sideShade
  )) * mix(half3(1.0), finalColor, half(iLobeBody.x));
  if (iBevelShade.y > 0.0 && sideShade > 0.0) {
    float2 wallRay = shadeNormal.x * iLocalToPixelX +
      shadeNormal.y * iLocalToPixelY;
    float2 wallPixel = pixelCoord + distFromEdge * wallRay;
    half3 outsideBackdrop = sharpBg.eval(wallPixel + 3.0 * wallRay).rgb;
    half3 insideBackdrop = sharpBg.eval(directPixel).rgb;
    finalColor += (outsideBackdrop - insideBackdrop) *
      half(iLensStrength * 0.08 * sideShade);
  }
  finalColor = mix(
    finalColor,
    mix(clearSurfaceColor, half3(1.0), half(liquidGlassClearRimOpacity(
      distFromEdge, pixelWidth, iLightAppearance
    ))),
    half(iMeasuredTransfer * (1.0 - iAdaptiveContrast) * (1.0 - iRimLighting.w))
  );
  finalColor = min(finalColor, half3(1.3));

  float alpha = clamp(0.5 - dist / pixelWidth, 0.0, 1.0);
  alpha += iRefractionInset * 0.0;
  if (contourRing && alpha < 1.0) {
    return half4(finalColor * half(alpha) +
        contourPage(pixelCoord, dist / pixelWidth, p, halfSize) * half(1.0 - alpha), 1.0);
  }
  if (iMergeCount > 0.0 && alpha < 1.0) {
    return half4(finalColor * half(alpha),
        half(alpha) + liquidGlassMergeContour(dist, mergeNormal) * half(1.0 - alpha));
  }

  return half4(finalColor * half(alpha), half(alpha));
}
)softglass";

inline sk_sp<SkRuntimeEffect> effect() {
    static const sk_sp<SkRuntimeEffect> compiled = peach_uikit_glass::compile(
            std::string(peach_uikit_glass::kContinuousSdf) + peach_uikit_glass::kPopoverShapeSdf + kProgram, false);
    return compiled;
}
}

#endif
