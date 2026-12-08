#pragma once

#include <array>
#include <cstdint>

struct OnePhysics;

namespace peach::physics {

constexpr uint32_t entityLimit = 1 << 20;
constexpr uint32_t maskWords = 8;
constexpr uint32_t componentCount = 5;

enum Column : uint32_t {
  entities, masks, motion, mass, shape, size, radius, height, friction, restitution,
  position, rotation, linear, angular, transformChanged, velocityChanged, columnCount,
};
constexpr std::array<uint32_t, columnCount> widths{
    1, maskWords, 1, 1, 1, 3, 1, 1, 1, 1, 3, 4, 3, 3, 1, 1};

struct Ray {
  float origin[3], direction[3], maxDistance;
};

struct Hit {
  uint32_t entity;
  float point[3], normal[3], distance;
};

struct Contact {
  uint32_t a, b, phase;
  float point[3], normal[3], impulse;
};

}

extern "C" {
OnePhysics* one_physics_create(const float* gravity, const uint32_t* components);
void one_physics_destroy(OnePhysics* world);
double one_physics_step(OnePhysics* world, uint32_t extent, float dt, uint32_t epoch,
    void* const* columns);
bool one_physics_raycast(OnePhysics* world, const peach::physics::Ray* ray,
    peach::physics::Hit* hit);
const peach::physics::Contact* one_physics_contacts(OnePhysics* world);
uint32_t one_physics_contact_count(OnePhysics* world);
}
