#pragma once

#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace peach::world {

template <typename Object>
bool parseOutputs(const Object& list, std::vector<RenderOutput>& out);

template <typename Object>
bool outputAssets(const Object& input, std::vector<RenderOutput>& out) {
  const auto list = input.get("outputs");
  return list.absent() || parseOutputs(list, out);
}

template <typename Object>
bool textureAssets(const Object& input, std::vector<Material::Map>& out) {
  const auto maps = input.get("maps");
  const uint32_t count = maps.count();
  if (count > 16) return false;
  for (uint32_t i = 0; i < count; ++i) {
    const auto entry = maps.at(i);
    auto& map = out.emplace_back();
    if (!entry.get("buffer").gpu(map.buffer, true)) return false;
    if (map.buffer) continue;
    map.target = entry.get("target").number();
    if (!entry.get("view").gpu(map.view) || !entry.get("sampler").gpu(map.sampler)) return false;
  }
  return true;
}

template <typename Object>
[[gnu::noinline]] bool computeAssets(const Object& computes, std::vector<ComputeAsset>& out) {
  for (uint32_t i = 0, count = computes.count(); i < count; ++i) {
    const auto item = computes.at(i);
    auto& compute = out.emplace_back();
    compute.id = item.get("id").number();
    if (!compute.id || !item.get("pipeline").gpu(compute.pipeline, true) ||
        !item.get("bindings").gpu(compute.bindings, true) ||
        !item.get("buffer").gpu(compute.buffer, true) ||
        bool(compute.pipeline) == bool(compute.buffer)) return false;
    if (!compute.pipeline) continue;
    compute.camera = item.get("camera").boolean();
    compute.depth = item.get("depth").boolean();
    compute.color = item.get("color").boolean();
    compute.lights = item.get("lights").boolean();
    const auto workgroup = item.get("workgroup");
    for (uint32_t axis = 0; axis < 3; ++axis)
      compute.workgroup[axis] = std::max(1u, workgroup.at(axis).number());
  }
  return true;
}

template <typename Object>
[[gnu::noinline]] bool cameraMaterialAssets(const Object& list, std::vector<CameraMaterial>& out) {
  for (uint32_t i = 0, count = list.count(); i < count; ++i) {
    const auto item = list.at(i);
    const auto id = [&](const char* name) { return item.get(name).number(); };
    out.push_back({id("camera"), id("target"), id("place"), id("material")});
    if (!out.back().camera || !out.back().material) return false;
  }
  return true;
}

template <typename Object>
[[gnu::noinline]] bool effectAssets(const Object& input, const Object& post, RenderAssets& out) {
  auto& p = out.effectPost;
  if (!post.get("input").gpu(p.input) || !post.get("grade").gpu(p.grade) ||
      !post.get("canvas").gpu(p.canvas) || !post.get("ldr").gpu(p.ldr) ||
      !post.get("depthOfField").gpu(p.depthOfField, true)) return false;
  const auto motion = post.get("motion");
  if (!motion.absent() && (!motion.get("blur").gpu(p.motionBlur) ||
      !motion.get("vertices").gpu(p.motionVertices))) return false;
  const auto temporal = post.get("temporal");
  if (!temporal.absent() && (!temporal.get("input").gpu(p.temporalInput) ||
      !temporal.get("surveyed").gpu(p.temporalSurveyed) || !temporal.get("survey").gpu(p.temporalSurvey) ||
      !temporal.get("resolve").gpu(p.temporalResolve) || !temporal.get("present").gpu(p.temporalPresent) ||
      !temporal.get("sampler").gpu(p.temporalSampler))) return false;
  const auto effects = input.get("effects");
  for (uint32_t i = 0, count = effects.count(); i < count; ++i) {
    const auto item = effects.at(i);
    auto& effect = out.effects.emplace_back();
    effect.id = item.get("id").number();
    effect.display = item.get("display").boolean();
    effect.depth = item.get("depth").boolean();
    effect.opaque = item.get("opaque").boolean();
    effect.lights = item.get("lights").boolean();
    if (!effect.id || !item.get("pipeline").gpu(effect.pipeline) ||
        !item.get("layout").gpu(effect.layout, true) || !textureAssets(item, effect.maps) ||
        effect.maps.empty() == bool(effect.layout)) return false;
  }
  return true;
}

template <typename Object>
[[gnu::noinline]] bool oceanWaveAssets(const Object& ocean, OceanResources& out) {
  for (size_t i = 0; i < out.passes.size(); ++i) {
    const auto item = ocean.get("passes").at(i);
    auto& pass = out.passes[i];
    if (!item.get("pipeline").gpu(pass.pipeline)) return false;
    for (size_t j = 0; j < pass.groups.size(); ++j) {
      pass.groups[j] = item.get("groups").at(j).number();
      if (!pass.groups[j]) return false;
    }
  }
  for (size_t i = 0; i < out.bindings.size(); ++i)
    if (!ocean.get("bindings").at(i).gpu(out.bindings[i])) return false;
  return true;
}

template <typename Object>
bool oceanAssets(const Object& input, OceanResources& out) {
  const auto ocean = input.get("ocean");
  if (ocean.absent()) return true;
  return ocean.get("layout").gpu(out.layout) && ocean.get("clock").gpu(out.clock, true) &&
      ocean.get("displacement").gpu(out.displacement) && ocean.get("differential").gpu(out.differential) &&
      ocean.get("sampler").gpu(out.sampler) && (!out.clock || oceanWaveAssets(ocean, out));
}

template <typename Object>
[[gnu::noinline]] bool environmentAssets(const Object& input, RenderEnvironment& out) {
  if (!input.get("layout").gpu(out.layout) || !input.get("sampler").gpu(out.sampler) ||
      !input.get("emptySky").gpu(out.emptySky) || !input.get("emptyProbe").gpu(out.emptyProbe, true) ||
      !input.get("sky").gpu(out.sky) || !input.get("reflectionSky").gpu(out.reflectionSky, true) ||
      !input.get("mip").gpu(out.mip)) return false;
  out.samples = input.get("samples").number();
  if (out.samples != 1 && out.samples != 4) return false;
  out.volumes = !input.get("emptyVolume").absent();
  if (!input.get("emptyVolume").gpu(out.emptyVolume, true)) return false;
  if (const auto probes = input.get("rayLighting"); !probes.absent() &&
      (!probes.get("input").gpu(out.probes.input) || !probes.get("output").gpu(out.probes.output) ||
       !probes.get("relight").gpu(out.probes.relight) || !probes.get("light").gpu(out.probes.light) ||
       !probes.get("capture").gpu(out.probes.capture))) return false;
  const auto cubes = input.get("cubes");
  for (uint32_t i = 0, count = cubes.count(); i < count; ++i) {
    const auto source = cubes.at(i);
    auto& cube = out.cubes.emplace_back();
    cube.id = source.get("id").number();
    if (!cube.id || !source.get("view").gpu(cube.view)) return false;
  }
  return true;
}

namespace animation {
template <typename Object>
[[gnu::noinline]] bool materialGpu(const Object& source, Material& material) {
  if (source.absent()) return false;
  auto& skin = *(material.skin = std::make_unique<Material::Skin>());
  if (!source.get("scene").gpu(skin.scene) ||
      !source.get("reflection").gpu(skin.reflection, true) ||
      !source.get("motion").gpu(skin.motion, true) ||
      !source.get("display").gpu(skin.display, true) ||
      !source.get("survey").gpu(skin.survey, true) ||
      !source.get("layout").gpu(skin.layout)) return false;
  if (material.flags.shadows) {
    const auto shadows = source.get("shadows");
    for (size_t j = 0; j < skin.shadows.size(); ++j)
      if (!shadows.at(j).gpu(skin.shadows[j])) return false;
  }
  return true;
}
}

template <typename Object>
bool assets(const Object& input, RenderAssets& out) {
  out.skinned = input.get("skinned").boolean();
  out.areaLights = input.get("areaLights").boolean();
  const auto meshes = input.get("meshes");
  const auto meshCount = meshes.count();
  out.meshes.reserve(meshCount);
  for (uint32_t i = 0; i < meshCount; ++i) {
    const auto item = meshes.at(i);
    Mesh mesh;
    mesh.id = item.get("id").number();
    const float radius = item.get("radius").scalar();
    if (!std::isfinite(radius) ||
        !item.get("vertices").gpu(mesh.vertices) || !item.get("indices").gpu(mesh.indices) ||
        !item.get("attrs").gpu(mesh.attrs)) return false;
    if (out.skinned && !item.get("skin").gpu(mesh.skin, true)) return false;
    mesh.bounds = {mesh.id, item.get("count").number(), mesh.skin ? -radius : radius};
    if (const auto lods = item.get("lods"); !lods.absent())
      for (uint32_t j = 0, levels = lods.count(); j < levels; ++j)
        mesh.bounds.lods.push_back({lods.at(j).get("mesh").number(), lods.at(j).get("below").scalar()});
    const bool index16 = item.get("index16").boolean();
    mesh.indexFormat = index16 ? wgpu::IndexFormat::Uint16 : wgpu::IndexFormat::Uint32;
    if (radius < 0 || uint64_t(mesh.bounds.indexCount) * (index16 ? 2 : 4) > mesh.indices.GetSize()) return false;
    out.meshes.push_back(std::move(mesh));
  }
  const auto materials = input.get("materials");
  const auto materialCount = materials.count();
  out.materials.reserve(materialCount);
  for (uint32_t i = 0; i < materialCount; ++i) {
    const auto item = materials.at(i);
    Material material;
    material.id = item.get("id").number();
    material.flags = {material.id, item.get("opaque").boolean(), item.get("liquid").boolean(),
        item.get("ocean").boolean(), item.get("shadows").boolean(), item.get("displaced").boolean(),
        item.get("defaultMaterial").boolean(), item.get("depthWrite").boolean(), false, false,
        item.get("ssr").boolean()};
    if (!item.get("scene").gpu(material.scene) || !item.get("reflection").gpu(material.reflection, true) ||
        !item.get("motion").gpu(material.motion, true) ||
        !item.get("display").gpu(material.display, true) ||
        !item.get("survey").gpu(material.survey, true) ||
        !item.get("particles").gpu(material.particles, true) ||
        !item.get("uniform").gpu(material.uniform) || !item.get("layout").gpu(material.layout, true))
      return false;
    const auto shadowVariants = item.get("shadowVariants");
    if (shadowVariants.count()) {
      for (size_t j = 0; j < material.shadowVariants.size(); ++j)
        if (!shadowVariants.at(j).gpu(material.shadowVariants[j])) return false;
    }
    material.flags.display = bool(material.display);
    if (const auto levels = item.get("levels"); !levels.absent()) {
      auto& sort = *(material.levels = std::make_unique<Material::Levels>());
      material.flags.levels = true;
      if (!levels.get("pipeline").gpu(sort.pipeline) || !levels.get("input").gpu(sort.input) ||
          !levels.get("maps").gpu(sort.maps, true)) return false;
    }
    if (!textureAssets(item, material.maps) || material.maps.empty() == bool(material.layout)) return false;
    if (out.skinned && !animation::materialGpu(item.get("skin"), material)) return false;
    out.materials.push_back(std::move(material));
  }
  const auto luts = input.get("luts");
  for (uint32_t i = 0, count = luts.count(); i < count; ++i) {
    const auto item = luts.at(i);
    auto& lut = out.luts.emplace_back();
    lut.id = item.get("id").number();
    if (!lut.id || !item.get("group").gpu(lut.group)) return false;
  }
  const auto overlay = [&](const Object& item, DepthOverlay& pass) {
    if (item.absent()) return true;
    pass.resolved = item.get("resolved").boolean();
    return item.get("pipeline").gpu(pass.pipeline) &&
        item.get("halfPipeline").gpu(pass.halfPipeline, true) &&
        item.get("uniform").gpu(pass.uniform);
  };
  const auto occlusion = input.get("occlusion");
  if (!occlusion.absent() && (!occlusion.get("cells").gpu(out.occlusion.cells) ||
      !occlusion.get("gather").gpu(out.occlusion.gather) || !occlusion.get("hide").gpu(out.occlusion.hide))) return false;
  const auto ssr = input.get("ssr");
  if (!ssr.absent() && (!ssr.get("layout").gpu(out.ssr.layout) ||
      !ssr.get("capture").gpu(out.ssr.capture) || !ssr.get("mip").gpu(out.ssr.mip) ||
      !ssr.get("sampler").gpu(out.ssr.sampler) || !ssr.get("emptyGroup").gpu(out.ssr.emptyGroup) ||
      !ssr.get("frameUniform").gpu(out.ssr.frameUniform) ||
      !ssr.get("captureUniform").gpu(out.ssr.captureUniform))) return false;
  if (!overlay(input.get("ao"), out.ao) || !overlay(input.get("volumetricFog"), out.volumetricFog) ||
      !input.get("displayLayer").gpu(out.displayLayer, true) ||
      !input.get("reflectionSky").gpu(out.reflectionSky, true)) return false;
  const auto computes = input.get("computes");
  if (!computes.absent() && !computeAssets(computes, out.computes)) return false;
  const auto cameraMaterials = input.get("cameraMaterials");
  if (!cameraMaterials.absent() && !cameraMaterialAssets(cameraMaterials, out.cameraMaterials)) return false;
  const auto post = input.get("effectPost");
  const auto environment = input.get("environment");
  return (post.absent() || effectAssets(input, post, out)) &&
      (environment.absent() || environmentAssets(environment, out.environment)) &&
      outputAssets(input, out.outputs) && oceanAssets(input, out.ocean);
}

template <typename Object>
bool resources(const Object& input, RenderResources& out) {
  if (!input.get("device").gpu(out.device) || !input.get("frame").gpu(out.frame) ||
      !input.get("batch").gpu(out.batch) || !input.get("sceneLayout").gpu(out.sceneLayout) ||
      !input.get("batchLayout").gpu(out.batchLayout) ||
      !input.get("shadowLayout").gpu(out.shadowLayout) ||
      !input.get("atlasReadLayout").gpu(out.atlasReadLayout) ||
      !input.get("liquidLayout").gpu(out.liquidLayout) ||
      !input.get("reflectionSampler").gpu(out.reflectionSampler) ||
      !input.get("shadowSampler").gpu(out.shadowSampler) ||
      !input.get("atlasShadow").gpu(out.atlasShadow) ||
      !input.get("atlasClear").gpu(out.atlasClear) ||
      !input.get("sky").gpu(out.sky) ||
      !input.get("clusterPipeline").gpu(out.clusterPipeline) ||
      !input.get("clusterParams").gpu(out.clusterParams) ||
      !input.get("clusterCounts").gpu(out.clusterCounts) ||
      !input.get("clusterIndices").gpu(out.clusterIndices) ||
      !input.get("postUniform").gpu(out.postUniform) ||
      !input.get("neutralLut").gpu(out.neutralLut)) return false;
  out.batchStride = input.get("batchStride").number();
  out.maxBatches = input.get("maxBatches").number();
  out.frameStride = std::max<uint32_t>(256, input.get("frameStride").number());
  out.lightsPerCluster = std::max<uint32_t>(1, input.get("lightsPerCluster").number());
  out.maxCascades = std::clamp(input.get("maxCascades").number(), 1u, 4u);
  out.atlasSize = std::clamp(input.get("atlasSize").number(), 512u, 8192u);
  out.sunShadow16 = input.get("sunShadow16").boolean();
  out.positionOnlyShadows = input.get("positionOnlyShadows").boolean();
  out.resolvedDepth = input.get("resolvedDepth").boolean();
  out.hdrFormat = input.get("hdr11").boolean()
      ? wgpu::TextureFormat::RG11B10Ufloat
      : wgpu::TextureFormat::RGBA16Float;
  if (!out.batchStride || out.batchStride % 256 || !out.maxBatches ||
      out.frameStride % 256 || uint64_t(out.frameStride) * kFrameSlots > out.frame.GetSize() ||
      uint64_t(out.batchStride) * out.maxBatches > out.batch.GetSize()) return false;
  for (size_t i = 0; i < out.clear.size(); ++i)
    if (!input.get("clear").at(i).gpu(out.clear[i])) return false;
  for (size_t i = 0; i < out.shadows.size(); ++i) {
    if (!input.get("shadows").at(i).gpu(out.shadows[i])) return false;
  }
  return assets(input, out);
}

template <typename Object>
bool fullscreenPass(const Object& input, FullscreenPass& out, bool present = false) {
  out.load = input.get("load").boolean();
  return input.get("pipeline").gpu(out.pipeline) && input.get("bindings").gpu(out.bindings) &&
      input.get("target").gpu(out.target, present);
}

template <typename Object>
bool targets(const Object& input, RenderTargets& out) {
  if (!input.get("color").gpu(out.color) || !input.get("depth").gpu(out.depth) ||
      !input.get("scene").gpu(out.scene, true) || !input.get("hdr").gpu(out.hdr))
    return false;
  out.transientColor = input.get("transientColor").boolean();
  const auto bloom = input.get("bloom");
  if (!bloom.absent()) {
    const uint32_t count = bloom.count();
    if (count < 2 || count > 16) return false;
    out.bloom.resize(count);
    for (uint32_t i = 0; i < count; ++i)
      if (!fullscreenPass(bloom.at(i), out.bloom[i], i + 1 == count)) return false;
  }
  return true;
}

template <typename Object>
[[gnu::noinline]] bool parseOutputs(const Object& list, std::vector<RenderOutput>& out) {
  for (uint32_t i = 0, count = list.count(); i < count; ++i) {
    const auto item = list.at(i);
    auto& output = out.emplace_back();
    output.id = item.get("id").number();
    if (!output.id || !targets(item, output.targets) || !item.get("output").gpu(output.output) ||
        !item.get("sample").gpu(output.sample)) return false;
    output.width = output.targets.hdr.GetWidth();
    output.height = output.targets.hdr.GetHeight();
    output.targets.depthRetained = item.get("depthRetained").boolean();
    output.targets.linear = item.get("linear").boolean();
    output.targets.data = item.get("data").boolean();
    const auto mips = item.get("mips");
    if (mips.count() > 32) return false;
    for (uint32_t j = 0, count = mips.count(); j < count; ++j)
      if (!fullscreenPass(mips.at(j), output.targets.mips.emplace_back())) return false;
  }
  return true;
}

inline std::optional<SceneSettings> sceneSettings(std::span<const float, 6> w,
    std::span<const uint32_t, kFrameSlots> cameras) {
  if (!std::ranges::all_of(w, [](float value) { return std::isfinite(value); }) ||
      w[0] <= 0 || w[4] <= 0 || w[5] <= 0)
    return {};
  SceneSettings next{{}, w[0], w[1], w[2], w[3], w[4], w[5]};
  std::ranges::copy(cameras, next.cameras.begin());
  return next;
}

}
