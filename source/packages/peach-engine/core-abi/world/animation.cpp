#include "world.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>

namespace peach::world {

peach_status animationAsset(peach_world* world, uint32_t id, std::span<const uint32_t> words) {
  if (!world) return PEACH_E_INVALID;
  auto& state = animator(*world);
  if (!state) state = std::make_shared<Animator>();
  return state->asset(id, words);
}

peach_status animate(peach_world* world, float dt, std::span<uint32_t> words) {
  if (!world) return PEACH_E_INVALID;
  auto& state = animator(*world);
  if (!state) state = std::make_shared<Animator>();
  return state->tick(dt, words);
}
namespace animation {
using namespace core;

float scalar(uint32_t word) {
  return std::bit_cast<float>(word);
}

float number(uint32_t word, float fallback = 0) {
  const float value = scalar(word);
  return std::isfinite(value) ? value : fallback;
}

Vec4 vec4(const uint32_t* words, uint32_t width = 4) {
  return {scalar(words[0]), scalar(words[1]), scalar(words[2]), width == 4 ? scalar(words[3]) : 0};
}

Vec3 xyz(Vec4 v) { return {v.x, v.y, v.z}; }

Vec4 scale(Vec4 v, float x) { return {v.x * x, v.y * x, v.z * x, v.w * x}; }
Vec4 add(Vec4 a, Vec4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
float dot(Vec4 a, Vec4 b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }

Vec4 normalized(Vec4 q) {
  const float length = std::sqrt(dot(q, q));
  return length > 0 && std::isfinite(length) ? scale(q, 1 / length) : Vec4{0, 0, 0, 1};
}

Vec4 slerp(Vec4 a, Vec4 b, float t) {
  a = normalized(a);
  b = normalized(b);
  float cos = dot(a, b);
  if (cos < 0) {
    b = scale(b, -1);
    cos = -cos;
  }
  if (cos > .9995f) return normalized(add(scale(a, 1 - t), scale(b, t)));
  const float angle = std::acos(cos);
  const auto sin = [](float x) { return float(core::sinCos(x).sin); };
  return scale(add(scale(a, sin((1 - t) * angle)), scale(b, sin(t * angle))), 1 / sin(angle));
}

Pose mix(const Pose& a, const Pose& b, float t) {
  const auto lerp = [t](Vec3 u, Vec3 v) {
    return Vec3{u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t, u.z + (v.z - u.z) * t};
  };
  return {lerp(a.position, b.position), slerp(a.rotation, b.rotation, t), lerp(a.scale, b.scale)};
}

Mat4 matrix(const Pose& pose) {
  const auto [x, y, z, w] = normalized(pose.rotation);
  const auto [sx, sy, sz] = pose.scale;
  return {{
      (1 - 2 * (y*y + z*z)) * sx, 2 * (x*y + z*w) * sx, 2 * (x*z - y*w) * sx, 0,
      2 * (x*y - z*w) * sy, (1 - 2 * (x*x + z*z)) * sy, 2 * (y*z + x*w) * sy, 0,
      2 * (x*z + y*w) * sz, 2 * (y*z - x*w) * sz, (1 - 2 * (x*x + y*y)) * sz, 0,
      pose.position.x, pose.position.y, pose.position.z, 1,
  }};
}

float playhead(float time, float duration, bool loop) {
  if (duration == 0 || !std::isfinite(time)) return 0;
  if (!loop) return std::clamp(time, 0.f, duration);
  const float wrapped = std::fmod(time, duration);
  return wrapped < 0 ? wrapped + duration : wrapped;
}

bool moving(float time, float duration, float speed, bool loop) {
  return duration > 0 && ((speed > 0 && (loop || time < duration)) ||
                          (speed < 0 && (loop || time > 0)));
}

uint32_t valueWidth(uint32_t path) { return path == 1 ? 4 : 3; }

size_t trackSize(std::span<const uint32_t> words) {
  return size_t(words[3]) * (1 + valueWidth(words[1]) * (words[2] == 2 ? 3 : 1));
}

Vec4 sample(std::span<const uint32_t> words, float time) {
  const uint32_t path = words[1], mode = words[2], count = words[3];
  const uint32_t lanes = valueWidth(path);
  const auto times = words.subspan(4, count);
  const auto key = [&](size_t index, size_t part = 1) {
    return vec4(words.data() + 4 + count + (mode == 2 ? index * 3 + part : index) * lanes, lanes);
  };
  const auto at = std::upper_bound(times.begin(), times.end(), time,
      [](float t, uint32_t keyTime) { return t < scalar(keyTime); });
  if (at == times.begin()) return key(0);
  const size_t hi = at - times.begin(), lo = hi - 1;
  const Vec4 a = key(lo);
  if (mode == 1 || hi == times.size() || scalar(times[lo]) == time) return a;
  const Vec4 b = key(hi);
  const float dt = scalar(times[hi]) - scalar(times[lo]);
  const float t = (time - scalar(times[lo])) / dt;
  if (mode == 0) return path == 1 ? slerp(a, b, t) : add(scale(a, 1 - t), scale(b, t));
  const float t2 = t * t, t3 = t2 * t;
  const auto outgoing = scale(key(lo, 2), dt * (t3 - 2 * t2 + t));
  const auto incoming = scale(key(hi, 0), dt * (t3 - t2));
  return add(add(scale(a, 2 * t3 - 3 * t2 + 1), outgoing),
      add(scale(b, -2 * t3 + 3 * t2), incoming));
}

}

using namespace animation;

const Animator::Asset* Animator::find(uint32_t id, uint32_t kind) const {
  const auto at = std::ranges::lower_bound(assets_, id, {}, &Asset::id);
  return at != assets_.end() && at->id == id && at->words[0] == kind ? &*at : nullptr;
}

peach_status Animator::asset(uint32_t id, std::span<const uint32_t> words) {
  if (!id) return PEACH_E_INVALID;
  const auto at = std::ranges::lower_bound(assets_, id, {}, &Asset::id);
  const bool exists = at != assets_.end() && at->id == id;
  if (words.empty()) {
    if (exists) assets_.erase(at);
    return PEACH_OK;
  }
  if (words.size() < 2) return PEACH_E_INVALID;
  float duration = 0;
  const uint32_t count = words[1];
  if (words[0] == 1) {
    auto tracks = words.subspan(2);
    for (uint32_t i = 0; i < count; ++i) {
      if (tracks.size() < 4 || tracks[1] > 2 || tracks[2] > 2 || !tracks[3] ||
          tracks[3] > (tracks.size() - 4) / (1 + valueWidth(tracks[1]) * (tracks[2] == 2 ? 3 : 1)))
        return PEACH_E_INVALID;
      duration = std::max(duration, scalar(tracks[3 + tracks[3]]));
      tracks = tracks.subspan(4 + trackSize(tracks));
    }
    if (!tracks.empty()) return PEACH_E_INVALID;
  } else if (words[0] == 2 && words.size() > 2) {
    const uint32_t joints = words[2];
    auto skeleton = words.subspan(3);
    if (!count || !joints || joints > 65536 || count > skeleton.size() / 12 ||
        skeleton.size() - size_t(count) * 12 != size_t(joints) * 17)
      return PEACH_E_INVALID;
    std::vector<uint8_t> visited(count);
    for (uint32_t i = 0; i < count; ++i, skeleton = skeleton.subspan(12)) {
      const uint32_t node = skeleton[0], parent = skeleton[1];
      if (node >= count || visited[node] ||
          (parent != UINT32_MAX && (parent >= count || !visited[parent]))) return PEACH_E_INVALID;
      visited[node] = 1;
    }
    for (uint32_t i = 0; i < joints; ++i, skeleton = skeleton.subspan(17))
      if (skeleton[0] >= count) return PEACH_E_INVALID;
  } else {
    return PEACH_E_INVALID;
  }
  if (exists) {
    at->duration = duration;
    at->words.assign(words.begin(), words.end());
  } else {
    assets_.insert(at, {id, duration, {words.begin(), words.end()}});
  }
  return PEACH_OK;
}

void Animator::palette(const Asset& skeleton, const PoseSample& state, std::span<core::Mat4> out) {
  const size_t size = skeleton.words[1];
  const uint32_t* data = skeleton.words.data() + 3;
  from_.resize(size);
  to_.resize(size);
  world_.resize(size);
  const auto rest = [](const uint32_t* node) -> Pose {
    return {xyz(vec4(node + 2, 3)), vec4(node + 5), xyz(vec4(node + 9, 3))};
  };
  for (size_t i = 0; i < size; ++i) {
    const auto* node = data + i * 12;
    to_[node[0]] = from_[node[0]] = rest(node);
  }
  const auto read = [size](const Asset* clip, float time, std::span<Pose> poses) {
    if (!clip) return;
    auto track = std::span(clip->words).subspan(2);
    while (!track.empty()) {
      if (track[0] < size) {
        const auto value = sample(track, time);
        auto& pose = poses[track[0]];
        if (track[1] == 0) pose.position = xyz(value);
        else if (track[1] == 1) pose.rotation = normalized(value);
        else pose.scale = xyz(value);
      }
      track = track.subspan(4 + trackSize(track));
    }
  };
  read(state.from, state.fromTime, from_);
  read(state.to, state.toTime, to_);
  for (size_t i = 0; i < size; ++i) {
    const auto* node = data + i * 12;
    Pose pose = from_[node[0]];
    if (state.to) pose = mix(pose, to_[node[0]], state.blend);
    if (state.weight < 1.f) pose = mix(rest(node), pose, state.weight);
    auto& result = world_[node[0]];
    result = matrix(pose);
    if (node[1] != UINT32_MAX) mat4Mul(world_[node[1]], result, &result);
  }
  const uint32_t* joint = data + size * 12;
  for (size_t i = 0; i < out.size(); ++i, joint += 17) {
    core::Mat4 inverse;
    std::memcpy(inverse.m, joint + 1, sizeof(inverse));
    mat4Mul(world_[joint[0]], inverse, &out[i]);
  }
}

peach_status Animator::tick(float dt, std::span<uint32_t> words) {
  constexpr size_t playerSize = 8, skinSize = 3;
  if (words.size() < 2 || !std::isfinite(dt) || dt < 0) return PEACH_E_INVALID;
  const uint32_t players = words[0], skins = words[1];
  words = words.subspan(2);
  if (players > words.size() / playerSize ||
      (words.size() - size_t(players) * playerSize) % skinSize ||
      (words.size() - size_t(players) * playerSize) / skinSize != skins)
    return PEACH_E_INVALID;

  samples_.clear();
  for (uint32_t i = 0; i < players; ++i, words = words.subspan(playerSize)) {
    const auto* from = find(words[0], 1);
    const auto* to = find(words[1], 1);
    const float speed = number(words[3], 1), weight = std::clamp(number(words[4], 1), 0.f, 1.f);
    const bool playing = words[5] & 1, loop = words[5] & 2;
    const float time = number(words[2]);
    const float fromTime = from ? playhead(time + (playing ? dt * speed : 0), from->duration, loop) : time;
    const float duration = std::max(0.f, number(words[6]));
    float elapsed = std::max(0.f, number(words[7]));
    if (to && playing) elapsed = std::min(duration, elapsed + dt);
    const float blend = to ? (duration > 0 ? std::min(1.f, elapsed / duration) : 1.f) : 0.f;
    const float toTime = to ? playhead((speed < 0 ? to->duration : 0.f) + elapsed * speed, to->duration, loop) : 0.f;
    const bool complete = to && blend == 1;
    const bool active = playing && (to && !complete ? true
        : complete ? moving(toTime, to->duration, speed, loop)
        : from && moving(fromTime, from->duration, speed, loop));
    if (skins) samples_.push_back({from, to, fromTime, toTime, weight, blend});
    words[2] = std::bit_cast<uint32_t>(complete ? toTime : fromTime);
    words[5] = (active ? 1u : 0u) | (complete ? 2u : 0u);
    words[7] = std::bit_cast<uint32_t>(elapsed);
  }

  if (!skins) {
    if (!frame_.palettes.empty()) {
      frame_ = {.revision = frame_.revision + 1};
      scratch_ = {};
      std::vector<PoseSample>().swap(samples_);
      std::vector<core::Pose>().swap(from_);
      std::vector<core::Pose>().swap(to_);
      std::vector<core::Mat4>().swap(world_);
    }
    return PEACH_OK;
  }
  scratch_.palettes.clear();
  scratch_.joints.clear();
  const PoseSample rest{nullptr, nullptr, 0, 0, 1, 0};
  for (uint32_t i = 0; i < skins; ++i, words = words.subspan(skinSize)) {
    const auto [entity, skeleton, player] = std::array{words[0], words[1], words[2]};
    const auto* rig = find(skeleton, 2);
    if (!rig || !entity) continue;
    const size_t offset = scratch_.joints.size();
    const size_t count = rig->words[2];
    if (offset + count > UINT32_MAX) return PEACH_E_NO_MEMORY;
    scratch_.joints.resize(offset + count);
    const auto matrices = std::span(scratch_.joints).subspan(offset, count);
    palette(*rig, player < samples_.size() ? samples_[player] : rest, matrices);
    uint32_t hash = 2166136261u;
    for (const auto& matrix : matrices)
      for (float value : matrix.m) hash = (hash ^ std::bit_cast<uint32_t>(value)) * 16777619u;
    scratch_.palettes.push_back({entity, uint32_t(offset), uint32_t(count), hash});
  }
  if (frame_.palettes != scratch_.palettes || frame_.joints.size() != scratch_.joints.size() ||
      (!frame_.joints.empty() && std::memcmp(frame_.joints.data(), scratch_.joints.data(),
          frame_.joints.size() * sizeof(core::Mat4)) != 0)) {
    scratch_.revision = frame_.revision + 1;
    std::swap(frame_, scratch_);
  }
  return PEACH_OK;
}

}
