#include "physics.h"
#include "jolt-license.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/PlaneShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/SubShapeIDPair.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>

using namespace peach::physics;

namespace {
constexpr uint32_t maxBodies = 65536;
constexpr JPH::ObjectLayer stationary = 0, moving = 1;

class Layers final : public JPH::BroadPhaseLayerInterface,
    public JPH::ObjectVsBroadPhaseLayerFilter, public JPH::ObjectLayerPairFilter {
  JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
  JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
    return JPH::BroadPhaseLayer(layer);
  }
  bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
    return a == moving || b == JPH::BroadPhaseLayer(moving);
  }
  bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
    return a == moving || b == moving;
  }
};

JPH::Vec3 vec(const float* data) { return JPH::Vec3(data[0], data[1], data[2]); }

bool store(float* dst, JPH::Vec3Arg value) {
  if (vec(dst) == value) return false;
  dst[0] = value.GetX();
  dst[1] = value.GetY();
  dst[2] = value.GetZ();
  return true;
}

JPH::Quat quat(const float* data) { return JPH::Quat(data[0], data[1], data[2], data[3]); }

bool store(float* dst, JPH::QuatArg value) {
  if (quat(dst) == value) return false;
  dst[0] = value.GetX();
  dst[1] = value.GetY();
  dst[2] = value.GetZ();
  dst[3] = value.GetW();
  return true;
}

bool finite(JPH::Vec3Arg v) {
  return std::isfinite(v.GetX()) && std::isfinite(v.GetY()) && std::isfinite(v.GetZ());
}

enum Motion : uint32_t { dynamic, statik, kinematic };
enum Shape : uint32_t { box, sphere, capsule, plane };

struct BodySpec {
  uint32_t motion, shape;
  std::array<float, 3> size;
  float mass, radius, height, friction, restitution;
  bool operator==(const BodySpec&) const = default;

  JPH::RefConst<JPH::Shape> makeShape() const {
    const auto half = vec(size.data()) * 0.5f;
    if (!std::isfinite(friction) || friction < 0 || !std::isfinite(restitution) ||
        restitution < 0 || restitution > 1 || motion > kinematic) return {};
    if (motion == dynamic && (!std::isfinite(mass) || mass <= 0)) return {};
    switch (shape) {
      case box:
        if (finite(half) && half.GetX() > 0 && half.GetY() > 0 && half.GetZ() > 0)
          return new JPH::BoxShape(half, std::min(0.05f,
              std::min({half.GetX(), half.GetY(), half.GetZ()}) * 0.5f));
        break;
      case sphere:
        if (std::isfinite(radius) && radius > 0) return new JPH::SphereShape(radius);
        break;
      case capsule:
        if (std::isfinite(radius) && radius > 0 && std::isfinite(height) && height > 0)
          return new JPH::CapsuleShape(0.5f * height, radius);
        break;
      case plane:
        if (motion == statik) return new JPH::PlaneShape(JPH::Plane(JPH::Vec3::sAxisY(), 0));
        break;
    }
    return {};
  }
};

struct Body {
  uint32_t entity;
  JPH::BodyID id;
  BodySpec spec;
  bool hasVelocity;
};

enum Phase : uint32_t { begin, persist, end };

uint64_t pairKey(JPH::BodyID a, JPH::BodyID b) {
  return uint64_t(a.GetIndexAndSequenceNumber()) << 32 | b.GetIndexAndSequenceNumber();
}

class Contacts final : public JPH::ContactListener {
  std::unordered_map<uint64_t, Contact> active;

  void add(const JPH::Body& a, const JPH::Body& b, const JPH::ContactManifold& manifold,
      const JPH::ContactSettings& settings, Phase phase) {
    Contact contact{uint32_t(a.GetUserData()), uint32_t(b.GetUserData()), phase, {}, {}, 0};
    store(contact.point, JPH::Vec3((manifold.GetWorldSpaceContactPointOn1(0) +
        manifold.GetWorldSpaceContactPointOn2(0)) * 0.5f));
    auto normal = manifold.mWorldSpaceNormal;
    if (contact.a > contact.b) {
      std::swap(contact.a, contact.b);
      normal = -normal;
    }
    store(contact.normal, normal);
    JPH::CollisionEstimationResult result;
    JPH::EstimateCollisionResponse(a, b, manifold, result, settings);
    for (float impulse : result.mContactImpulse) contact.impulse += impulse;
    active.insert_or_assign(pairKey(a.GetID(), b.GetID()), contact);
    events.push_back(contact);
  }

  void OnContactAdded(const JPH::Body& a, const JPH::Body& b,
      const JPH::ContactManifold& manifold, JPH::ContactSettings& settings) override {
    add(a, b, manifold, settings, begin);
  }

  void OnContactPersisted(const JPH::Body& a, const JPH::Body& b,
      const JPH::ContactManifold& manifold, JPH::ContactSettings& settings) override {
    add(a, b, manifold, settings, persist);
  }

  void OnContactRemoved(const JPH::SubShapeIDPair& pair) override {
    auto entry = active.find(pairKey(pair.GetBody1ID(), pair.GetBody2ID()));
    if (entry == active.end()) return;
    auto contact = entry->second;
    contact.phase = end;
    contact.impulse = 0;
    events.push_back(contact);
    active.erase(entry);
  }

 public:
  std::vector<Contact> events;
};
}

struct OnePhysics {
  std::array<uint32_t, componentCount> components;
  Layers layers;
  Contacts contacts;
  JPH::PhysicsSystem system;
  JPH::JobSystemSingleThreaded jobs{JPH::cMaxPhysicsJobs};
  JPH::TempAllocatorImplWithMallocFallback temporary{1024 * 1024};
  std::unordered_map<uint32_t, Body> bodies;
  uint32_t epoch = 0;

  OnePhysics(const float* gravity, const uint32_t* ids) {
    std::copy_n(ids, componentCount, components.begin());
    system.Init(maxBodies, 0, maxBodies, 20480, layers, layers, layers);
    system.SetGravity(vec(gravity));
    system.SetContactListener(&contacts);
  }

  JPH::BodyID createBody(uint32_t entity, const BodySpec& spec, JPH::Vec3Arg p, JPH::QuatArg q) {
    const auto shape = spec.makeShape();
    if (!shape) return {};
    const auto motion = spec.motion == statik ? JPH::EMotionType::Static :
        spec.motion == dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Kinematic;
    JPH::BodyCreationSettings settings(shape, p, q, motion,
        motion == JPH::EMotionType::Static ? stationary : moving);
    settings.mUserData = entity;
    settings.mFriction = spec.friction;
    settings.mRestitution = spec.restitution;
    if (motion == JPH::EMotionType::Dynamic) {
      settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
      settings.mMassPropertiesOverride.mMass = spec.mass;
    }
    return system.GetBodyInterfaceNoLock().CreateAndAddBody(settings,
        motion == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
  }
};

OnePhysics* one_physics_create(const float* gravity, const uint32_t* components) {
  if (!finite(vec(gravity))) return nullptr;
  for (uint32_t i = 0; i < componentCount; ++i)
    if (components[i] >= maskWords * 32) return nullptr;
  static std::once_flag initialized;
  std::call_once(initialized, [] {
    JPH::RegisterDefaultAllocator();
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();
  });
  return new OnePhysics(gravity, components);
}

void one_physics_destroy(OnePhysics* world) { delete world; }

double one_physics_step(OnePhysics* world, uint32_t extent, float dt, uint32_t epoch,
    void* const* columns) {
  if (extent > entityLimit || !std::isfinite(dt) || dt <= 0) return -1;
  if (world->epoch != epoch) world->contacts.events.clear();
  world->epoch = epoch;
  const auto ids = static_cast<const uint32_t*>(columns[entities]);
  const auto mask = static_cast<const uint32_t*>(columns[masks]);
  const auto motion = static_cast<const uint32_t*>(columns[Column::motion]);
  const auto mass = static_cast<const float*>(columns[Column::mass]);
  const auto shape = static_cast<const uint32_t*>(columns[Column::shape]);
  const auto size = static_cast<const float*>(columns[Column::size]);
  const auto radius = static_cast<const float*>(columns[Column::radius]);
  const auto height = static_cast<const float*>(columns[Column::height]);
  const auto friction = static_cast<const float*>(columns[Column::friction]);
  const auto restitution = static_cast<const float*>(columns[Column::restitution]);
  const auto pos = static_cast<float*>(columns[position]);
  const auto rot = static_cast<float*>(columns[rotation]);
  const auto lin = static_cast<float*>(columns[linear]);
  const auto ang = static_cast<float*>(columns[angular]);
  const auto moved = static_cast<uint32_t*>(columns[transformChanged]);
  const auto accelerated = static_cast<uint32_t*>(columns[velocityChanged]);
  const auto& [transform, rigidBody, collider, velocity, parent] = world->components;
  auto has = [mask](uint32_t row, uint32_t component) {
    return (mask[row * maskWords + component / 32] >> (component % 32)) & 1;
  };
  auto physical = [&](uint32_t row) {
    return ids[row] && has(row, transform) && has(row, rigidBody) && has(row, collider) && !has(row, parent);
  };
  auto& bodies = world->system.GetBodyInterfaceNoLock();
  auto remove = [&bodies](const Body& body) {
    bodies.RemoveBody(body.id);
    bodies.DestroyBody(body.id);
  };
  for (auto i = world->bodies.begin(); i != world->bodies.end();) {
    const auto row = i->first;
    if (row < extent && physical(row) && i->second.entity == ids[row]) {
      ++i;
    } else {
      remove(i->second);
      i = world->bodies.erase(i);
    }
  }
  for (uint32_t row = 0; row < extent; ++row) {
    if (!physical(row)) continue;
    const auto* boxSize = size + 3 * row;
    const BodySpec spec{motion[row], shape[row], {boxSize[0], boxSize[1], boxSize[2]},
        mass[row], radius[row], height[row], friction[row], restitution[row]};
    const auto p = vec(pos + 3 * row);
    const auto q = quat(rot + 4 * row);
    const float length = q.LengthSq();
    const bool hasVelocity = has(row, velocity);
    const auto l = hasVelocity ? vec(lin + 3 * row) : JPH::Vec3::sZero();
    const auto a = hasVelocity ? vec(ang + 3 * row) : JPH::Vec3::sZero();
    if (!finite(p) || !std::isfinite(length) || length < 1e-12f || !finite(l) || !finite(a))
      return -double(ids[row]);

    auto entry = world->bodies.find(row);
    const auto orientation = q.Normalized();
    if (entry == world->bodies.end() || entry->second.spec != spec) {
      const auto id = world->createBody(ids[row], spec, p, orientation);
      if (id.IsInvalid()) return -double(ids[row]);
      JPH::Vec3 initialLinear = l, initialAngular = a;
      if (entry != world->bodies.end()) {
        if (!hasVelocity && entry->second.spec.motion != statik && spec.motion != statik)
          bodies.GetLinearAndAngularVelocity(entry->second.id, initialLinear, initialAngular);
        remove(entry->second);
      }
      entry = world->bodies.insert_or_assign(row, Body{ids[row], id, spec, hasVelocity}).first;
      if (spec.motion != statik) bodies.SetLinearAndAngularVelocity(id, initialLinear, initialAngular);
    } else {
      const auto id = entry->second.id;
      bodies.SetPositionAndRotationWhenChanged(id, p, orientation,
          spec.motion == statik ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
      if (hasVelocity && spec.motion != statik) {
        JPH::Vec3 oldLinear, oldAngular;
        bodies.GetLinearAndAngularVelocity(id, oldLinear, oldAngular);
        if (l != oldLinear || a != oldAngular) bodies.SetLinearAndAngularVelocity(id, l, a);
      }
      entry->second.hasVelocity = hasVelocity;
    }
  }

  if (world->system.Update(dt, 1, &world->temporary, &world->jobs) != JPH::EPhysicsUpdateError::None)
    return -1;
  uint32_t first = entityLimit, last = 0;
  for (const auto& [row, body] : world->bodies) {
    if (body.spec.motion == statik) continue;
    JPH::RVec3 p;
    JPH::Quat q;
    bodies.GetPositionAndRotation(body.id, p, q);
    const bool movedPosition = store(pos + 3 * row, JPH::Vec3(p));
    const bool movedRotation = store(rot + 4 * row, q);
    if (movedPosition || movedRotation) {
      moved[row] = epoch;
      first = std::min(first, row);
      last = std::max(last, row + 1);
    }
    if (body.hasVelocity) {
      JPH::Vec3 l, a;
      bodies.GetLinearAndAngularVelocity(body.id, l, a);
      const bool movedLinear = store(lin + 3 * row, l);
      const bool movedAngular = store(ang + 3 * row, a);
      if (movedLinear || movedAngular) accelerated[row] = epoch;
    }
  }
  return last ? double(last) * entityLimit + first : 0;
}

bool one_physics_raycast(OnePhysics* world, const Ray* ray, Hit* hit) {
  const auto cast = JPH::RRayCast(vec(ray->origin), vec(ray->direction) * ray->maxDistance);
  JPH::RayCastResult result;
  if (!world->system.GetNarrowPhaseQueryNoLock().CastRay(cast, result)) return false;
  const JPH::BodyLockRead lock(world->system.GetBodyLockInterfaceNoLock(), result.mBodyID);
  if (!lock.Succeeded()) return false;
  const auto& body = lock.GetBody();
  const auto point = cast.GetPointOnRay(result.mFraction);
  hit->entity = uint32_t(body.GetUserData());
  store(hit->point, JPH::Vec3(point));
  store(hit->normal, body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
  hit->distance = result.mFraction * ray->maxDistance;
  return true;
}

const Contact* one_physics_contacts(OnePhysics* world) { return world->contacts.events.data(); }

uint32_t one_physics_contact_count(OnePhysics* world) { return uint32_t(world->contacts.events.size()); }
