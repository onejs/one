#pragma once

#include <optional>
#include <string>
#include <vector>

#include "../core/services/service_value.h"

namespace peach_paint { struct PaintLease; }

namespace peach::shell {

struct AnimatedStyleClaim {
  bool explicitOwner = false;
  std::string family, owner, generationKey;
  double generation = 0, version = 0;
  std::optional<double> anchor;
  std::vector<std::string> requested;
};

struct AnimatedStyleClaimReceipt {
  int handle = 0;
  bool changed = false;
};

AnimatedStyleClaimReceipt claimAnimatedStyle(int handle, const AnimatedStyleClaim& claim,
                                              const std::vector<std::string>& keys);
// whether every key is held by a lease owner of the style lease `handle` (0 holds none)
bool animatedStyleOwnsLaneKeys(int handle, const std::vector<std::string>& keys);
const std::vector<peach_paint::PaintLease>& paintStyleLeases(int handle);
void bindStyleLeaseNode(int handle, uint64_t node);
bool hasActiveStyleLease(int handle);
// the lease a screen transition acquires for `key`: {version, owner, keys}
peach::services::Value screenStyleLease(const std::string& key, double transition);
// the closing retirement of the owner `ownerKey` in the style lease `handle`, or undefined
peach::services::Value screenStyleRetirement(int handle, const std::string& ownerKey);
bool hasLiveAnimatedStyles();
double liveAnimatedStyleRevision();
void settlePendingMapperWriters();
}
