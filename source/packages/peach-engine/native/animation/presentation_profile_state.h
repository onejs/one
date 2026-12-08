#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace peach_animation {

struct ProfileSurface {
  uint32_t acknowledged = 0;
  std::array<unsigned, 3> counts{};
  unsigned bindings = 0;
};

struct ProfileDriveHistory {
  unsigned change = 0;
  bool accepted = false;
  int entry = -1;
  ProfileSurface* surface = nullptr;
  uint32_t surfaceAcknowledged = 0;
  std::vector<int> indexes;
  std::vector<double> previous, pending;

  ~ProfileDriveHistory();
  bool acknowledged() const {
    return accepted || (surface && surface->acknowledged != surfaceAcknowledged);
  }
  void clearContribution() const {
    if (surface && (change == 2 || (change == 1 && !acknowledged())))
      --surface->counts[change];
  }
  void unbind() {
    clearContribution();
    accept();
    if (surface) --surface->bindings;
    surface = nullptr;
    change = 0;
  }
  void accept() {
    if (!acknowledged()) return;
    for (size_t at = 0; at < indexes.size(); ++at) previous[indexes[at]] = pending[at];
    accepted = false;
    if (surface) surfaceAcknowledged = surface->acknowledged;
  }
  void sample(const std::vector<double>& values) {
    clearContribution();
    const bool didAcknowledge = acknowledged();
    bool changed = false, invalid = false;
    for (size_t at = 0; at < indexes.size(); ++at) {
      const int index = indexes[at];
      const double value = values[index];
      if (didAcknowledge) previous[index] = pending[at];
      changed |= previous[index] != value;
      invalid |= std::isnan(value);
      pending[at] = value;
    }
    change = invalid ? 2 : changed;
    accepted = false;
    if (surface) {
      surfaceAcknowledged = surface->acknowledged;
      if (change) ++surface->counts[change];
    }
  }
  bool candidate() const { return change == 2 || (change && !acknowledged()); }
};

void bindPresentationProfile(int id, ProfileDriveHistory& history);
void enablePresentationProfile(bool active);
bool presentationProfileEnabled();

}
