#ifndef PEACH_CORE_LEAF_RECORD_H_
#define PEACH_CORE_LEAF_RECORD_H_

#include "scene_snapshot.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace peach_pixel_surface { class Pin; }
namespace peach_walk { struct DecodedLeafPicture; }

// a leaf slot's portable paint record, the bytes a scene packet carries for it
// under one record type (a text's paragraph, an image's props): one store and
// one revision clock, so a publisher compares and emits every family the same
// way. an empty record keeps its type, so a cleared leaf still publishes
namespace peach_leaf_record {

struct View {
  uint16_t type = 0;
  uint64_t revision = 0;
  const uint8_t* bytes = nullptr;
  size_t length = 0;
};

// replaces the slot's record; the revision moves only when type or bytes change
void store(int slot, uint16_t type, std::vector<uint8_t> bytes,
           std::shared_ptr<peach_pixel_surface::Pin> pixels = {});
// same without copying when type and bytes already match; returns true when changed
bool store(int slot, uint16_t type, const uint8_t* bytes, size_t length);
// empties the slot's record of `type`; a record of another type stays; returns true when changed
bool clear(int slot, uint16_t type);
// a live picture keeps its previous decode while a replacement frame loads
std::shared_ptr<peach_walk::DecodedLeafPicture>& decodedPicture(int slot);
// one outstanding request per image key until paint succeeds or this leaf retires
bool setImageDemand(int slot, uint64_t token);
View read(int slot);
std::shared_ptr<peach_pixel_surface::Pin> pixels(int slot);
void release(int slot);
bool hasAny();
// empties the slot for a full re-import of its node; the same record stored again keeps
// its revision, so caches keyed by it survive
void withdraw(int slot);
void reset();
void snapshot(peach_core_scene::SnapshotWriter& out);
void restore(peach_core_scene::SnapshotReader& in);

}  // namespace peach_leaf_record

#endif
