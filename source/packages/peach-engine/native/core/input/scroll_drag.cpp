#include "scroll_drag.h"
#include "scroll_geometry.h"
#include "scroll_personality_rest.h"

#include <cmath>
#include <algorithm>
#include <utility>

namespace peach::scroll {
namespace {

double jmin(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}
double jmax(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}
double clamp(double value, double min, double max) { return jmax(min, jmin(max, value)); }

}  // namespace

PanMove admit_pan(const ScrollPersonality& scroll, PanState& state, const PanConfig& config,
                  double x, double y) {
  PanMove move;
  if (scroll.directional_lock() && config.directional_lock) {
    if (!state.dragging)
      state.lock = select_directional_lock(x - state.start_x, y - state.start_y,
                                           config.horizontal || config.zoom, !config.horizontal || config.zoom,
                                           state.lock);
    if (state.lock == DirectionalLock::horizontal) y = state.start_y;
    if (state.lock == DirectionalLock::vertical) x = state.start_x;
  }
  move.x = x;
  move.y = y;
  const double dx = x - state.start_x, dy = y - state.start_y;
  const double radial = std::hypot(dx, dy);
  if (!state.dragging && radial < 8) return move;
  if (!state.dragging) {
    if (config.zoom) {
      const double threshold = scroll.android() ? 8.0 : 10.0;
      if (radial + 0.0001 < threshold) return move;
      const bool horizontal = std::fabs(dx) > std::fabs(dy);
      if (horizontal ? !config.span_x : !config.span_y) return move;
      if (!scroll.android() && radial > 0) {
        const double sx = (dx / radial) * threshold;
        const double sy = (dy / radial) * threshold;
        move.slop = config.horizontal ? sx : sy;
        move.cross_slop = config.horizontal ? sy : sx;
      }
    } else {
      const double delta = config.horizontal ? x - state.slop_x : y - state.slop_y;
      const double cross = config.horizontal ? y - state.slop_y : x - state.slop_x;
      move.slop = scroll.touch_slop(delta);
      const Admission admission = scroll.drag_admission(delta, cross);
      if (admission == Admission::pending) return move;
      if (admission == Admission::reject) {
        if (scroll.rejected_move_moves_slop_origin()) {
          state.slop_x = state.last_x = x;
          state.slop_y = state.last_y = y;
          move.origin_moved = true;
        }
        return move;
      }
      if (config.yield_at_edge &&
          ((delta > 0 && config.offset <= config.min) || (delta < 0 && config.offset >= config.max)))
        return move;
    }
    move.began = true;
  }
  move.handled = true;
  return move;
}

double dragged_offset(double raw, Range range, double dimension, bool overscroll,
                      double coefficient, double decoration) {
  if (!overscroll) return clamp(raw, range.min, range.max);
  if (raw < range.min) return range.min - ios_rubber_band(range.min - raw, dimension, coefficient, decoration);
  if (raw > range.max) return range.max + ios_rubber_band(raw - range.max, dimension, coefficient);
  return raw;
}

double virtual_offset(double displayed, Range range, double dimension, bool overscroll,
                      double coefficient, double decoration) {
  if (!overscroll) return clamp(displayed, range.min, range.max);
  if (displayed < range.min)
    return range.min - inverse_ios_rubber_band(range.min - displayed, dimension, coefficient, decoration);
  if (displayed > range.max)
    return range.max + inverse_ios_rubber_band(displayed - range.max, dimension, coefficient);
  return displayed;
}

double accumulate_edge_pull(double previous, double unconsumed, double delta) {
  if (unconsumed != 0) return previous + unconsumed;
  if (delta * previous < 0) {
    previous += delta;
    if (previous * delta > 0) return 0;
  }
  return previous;
}

DragStep advance_drag(double raw, double delta, double pull, Range range, double dimension,
                      bool overscroll, double coefficient, double decoration) {
  raw += delta;
  if (!overscroll) {
    const double next = clamp(raw, range.min, range.max);
    return {next, next, accumulate_edge_pull(pull, raw - next, delta)};
  }
  raw = clamp(raw, range.min - dimension * 3, range.max + dimension * 3);
  return {raw, dragged_offset(raw, range, dimension, true, coefficient, decoration), pull};
}

bool PanContacts::begin(double id, double x, double y) {
  const bool first = contacts_.empty();
  if (first) { x_ = x; y_ = y; }
  for (auto& contact : contacts_)
    if (contact.id == id) {
      contact = {id, x, y, 0, true};
      return first;
    }
  contacts_.push_back({id, x, y, 0, true});
  return first;
}

// uikit ignores stationary contacts when the scroll view cannot pinch zoom
int PanContacts::move(double id, bool repeated, bool ignores_stationary, const double* changes, size_t count) {
  if (std::none_of(contacts_.begin(), contacts_.end(), [id](const auto& c) { return c.id == id; })) return 0;
  if (repeated) return 2;
  double dx = 0, dy = 0;
  size_t previously_moving = 0;
  for (auto& contact : contacts_) {
    previously_moving += contact.moving;
    contact.magnitude = 0;
  }
  for (size_t i = 0; i < count; i++) {
    for (auto& contact : contacts_) {
      if (contact.id != changes[i * 3]) continue;
      const double nx = changes[i * 3 + 1], ny = changes[i * 3 + 2];
      if (!std::isfinite(nx) || !std::isfinite(ny)) break;
      const double ex = nx - contact.x;
      const double ey = ny - contact.y;
      contact.magnitude = ex * ex + ey * ey;
      if (contact.moving) { dx += ex; dy += ey; }
      contact.x = nx;
      contact.y = ny;
      break;
    }
  }
  if (previously_moving > 0) {
    x_ += dx / previously_moving;
    y_ += dy / previously_moving;
  }
  if (contacts_.size() > 1 && ignores_stationary) {
    double max = 0;
    for (const auto& contact : contacts_) max = jmax(max, contact.magnitude);
    for (auto& contact : contacts_)
      contact.moving = !(contact.magnitude == 0 ? max > 2 : contact.magnitude < 0.1 * max);
  }
  return 1;
}

bool PanContacts::end(double id) {
  const auto at = std::find_if(contacts_.begin(), contacts_.end(), [id](const auto& c) { return c.id == id; });
  if (at == contacts_.end()) return false;
  contacts_.erase(at);
  if (std::none_of(contacts_.begin(), contacts_.end(), [](const auto& c) { return c.moving; }))
    for (auto& contact : contacts_) contact.moving = true;
  return contacts_.empty();
}

bool ScrollTransportRecords::adopt(const double* chain, size_t count, bool canceled, bool absolute, double& shift) {
  shift = 0;
  auto snapshot = canceled ? std::move(cancel_chain) : std::optional<std::vector<double>>{};
  if (canceled) cancel_chain.reset();
  if ((count > 0 && !chain) || absolute || count != order.size() ||
      (canceled && (!snapshot || snapshot->size() != count * 3)))
    return false;
  for (size_t i = 0; i < count; i++) {
    if (chain[i * 3] != transport[order[i]].node) return false;
    if (canceled && chain[i * 3] != (*snapshot)[i * 3]) return false;
  }
  for (size_t i = 0; i < count; i++) {
    auto& state = transport[order[i]];
    const size_t axis = state.horizontal ? 0 : 1;
    if (!canceled) { state.values[axis] = chain[i * 3 + 1]; continue; }
    const double delta = chain[i * 3 + 1] - (*snapshot)[i * 3 + 1] -
      (chain[i * 3 + 2] - (*snapshot)[i * 3 + 2]);
    if (delta == 0) continue;
    shift += delta;
    state.values[axis] += delta;
    state.values[axis + 2] += delta;
  }
  return true;
}

namespace {
std::u16string mirror_text(const std::vector<double>& buffer, size_t start, size_t size) {
  std::u16string text;
  text.reserve(size);
  for (size_t i = 0; i < size; i++) text.push_back(static_cast<char16_t>(buffer[start + i]));
  return text;
}
void append_text(std::vector<double>& buffer, const std::u16string& text) {
  for (char16_t value : text) buffer.push_back(value);
}
}

int MirrorRecords::retire(int owner, int runtime) {
  const auto at = active_.find({runtime, owner});
  if (at == active_.end()) return 0;
  const int handle = at->second;
  auto& allocation = allocations_[handle];
  active_.erase(at);
  auto& record = owners_[owner];
  if (record.current && allocations_[record.current].id == allocation.id) record.current = 0;
  retired_[{runtime, allocation.id}] = handle;
  return handle;
}

void MirrorRecords::remove_shell(int handle) {
  auto& owner = owners_[handle];
  owner.shell.reset();
  owner.motion.reset();
  owner.shift_x = owner.shift_y = 0;
  owner.state.fill(0);
  presentation_cache_.erase(owner.surface);
  ++presentation_revision_;
  const auto at = active_.find({0, handle});
  if (at != active_.end()) {
    if (owner.current && allocations_[owner.current].id == allocations_[at->second].id) owner.current = 0;
    allocations_.release(at->second);
    active_.erase(at);
  }
  erase_unused(handle);
}

void MirrorRecords::erase_unused(int handle) {
  const auto& owner = owners_[handle];
  // the surface handle is cached for the lifetime of this tracker
  if (owner.generation == 0 && owner.node == 0) return;
  if (owner.current || owner.shell || owner.shift_x != 0 || owner.shift_y != 0 ||
      writers_by_owner_.contains(handle) ||
      std::any_of(owner.state.begin(), owner.state.end(), [](double v) { return v != 0; })) return;
  for (const auto& [key, allocation] : active_) if (key.second == handle) return;
  for (const auto& [key, allocation] : retired_) if (allocations_[allocation].owner == handle) return;
  keys_.erase({owner.surface, owner.generation, owner.node});
  owners_.release(handle);
}

void MirrorRecords::snapshot(int handle, std::vector<double>& buffer) {
  const auto& allocation = allocations_[handle];
  const auto& owner = owners_[allocation.owner];
  buffer.assign(allocation.slots.begin(), allocation.slots.end());
  buffer.insert(buffer.end(), {owner.generation, owner.node,
    double(owner.surface.size()), double(allocation.id.size())});
  append_text(buffer, owner.surface);
  append_text(buffer, allocation.id);
}

std::vector<int> MirrorRecords::shell_at(int surface_owner, double x, double y) {
  const auto surface = owners_[surface_owner].surface;
  std::vector<int> matches;
  for (const auto& [key, handle] : keys_) {
    const auto& owner = owners_[handle];
    const auto* e = owner.shell.get();
    if (e && owner.surface == surface && e->scroll_enabled &&
        !(x < e->x || x > e->x + e->width || y < e->y || y > e->y + e->height))
      matches.push_back(handle);
  }
  const auto descendant = [&](int child, int ancestor) {
    double parent = owners_[child].shell->parent;
    for (size_t depth = 0; parent != -1 && depth < matches.size(); depth++) {
      if (parent == owners_[ancestor].node) return true;
      const auto at = std::find_if(matches.begin(), matches.end(), [&](int handle) { return owners_[handle].node == parent; });
      if (at == matches.end()) break;
      parent = owners_[*at].shell->parent;
    }
    return false;
  };
  std::sort(matches.begin(), matches.end(), [&](int left, int right) {
    return owners_[left].order < owners_[right].order;
  });
  std::stable_sort(matches.begin(), matches.end(), [&](int left, int right) {
    if (descendant(left, right)) return true;
    if (descendant(right, left)) return false;
    const auto& a = *owners_[left].shell;
    const auto& b = *owners_[right].shell;
    return a.width * a.height < b.width * b.height;
  });
  return matches;
}

const ShellEntry* MirrorRecords::shell_entry(int surface_owner, double generation, double node) {
  const auto at = keys_.find({owners_[surface_owner].surface, generation, node});
  return at == keys_.end() ? nullptr : owners_[at->second].shell.get();
}

std::vector<MirrorRecords::Hit> MirrorRecords::hits_at(int surface_owner, double x, double y) {
  std::vector<Hit> hits;
  for (const int match : shell_at(surface_owner, x, y)) {
    const auto& owner = owners_[match];
    hits.push_back({owner.generation, owner.node, owner.shell->parent});
  }
  return hits;
}

const std::vector<MirrorRecords::PresentationEntry>& MirrorRecords::presentation_entries(
    const std::u16string& surface, double generation) {
  if (const auto cached = presentation_cache_.find(surface);
      cached != presentation_cache_.end() && cached->second.generation == generation) {
    return cached->second.entries;
  }
  std::vector<std::pair<uint64_t, PresentationEntry>> matched;
  for (auto it = keys_.lower_bound({surface, generation, -INFINITY}); it != keys_.end(); ++it) {
    const auto& [surf, gen, node] = it->first;
    if (surf != surface || gen != generation) break;
    const auto& owner = owners_[it->second];
    if (!owner.shell) continue;
    const double minZ = std::isnan(owner.shell->min_zoom) ? 1.0 : owner.shell->min_zoom;
    const double maxZ = std::isnan(owner.shell->max_zoom) ? 1.0 : owner.shell->max_zoom;
    matched.push_back({owner.order, PresentationEntry{node, maxZ > minZ}});
  }
  if (matched.size() > 1) {
    std::sort(matched.begin(), matched.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
  }
  auto& slot = presentation_cache_[surface];
  slot.generation = generation;
  slot.entries.clear();
  slot.entries.reserve(matched.size());
  for (const auto& [order, entry] : matched) {
    (void)order;
    slot.entries.push_back(entry);
  }
  return slot.entries;
}

std::vector<int> MirrorRecords::shell_handles(int owner) {
  if (owner) return owners_[owner].shell ? std::vector{owner} : std::vector<int>{};
  std::vector<int> handles;
  for (const auto& [key, handle] : keys_)
    if (owners_[handle].shell) handles.push_back(handle);
  std::sort(handles.begin(), handles.end(), [&](int lhs, int rhs) {
    return owners_[lhs].order < owners_[rhs].order;
  });
  return handles;
}

std::array<double, 2> MirrorRecords::shell_slot_range() {
  double first = INFINITY, last = -1;
  for (const auto& [key, handle] : keys_) {
    const auto* entry = owners_[handle].shell.get();
    if (!entry) continue;
    for (const double slot : {entry->slot_x, entry->slot_y, entry->slot_version, entry->slot_displacement_y}) {
      if (!(slot >= 0)) continue;
      first = std::min(first, slot);
      last = std::max(last, slot);
    }
    for (const double slot : speculative_slots(handle)) {
      if (slot < 0) continue;
      first = std::min(first, slot);
      last = std::max(last, slot);
    }
  }
  return last < first ? std::array{0.0, 0.0} : std::array{first, last - first + 1};
}

std::array<double, 3> MirrorRecords::speculative_slots(int handle) {
  const auto* owner = owners_.get(handle);
  if (!owner || !owner->current) return {-1, -1, -1};
  const auto& slots = allocations_[owner->current].slots;
  return {slots[kPointerTime], slots[kPointerOriginX], slots[kPointerOriginY]};
}

std::vector<MirrorRecords::TraceEntry> MirrorRecords::trace_entries() {
  std::vector<TraceEntry> entries;
  for (int handle : shell_handles()) {
    const auto& owner = owners_[handle];
    const auto& entry = *owner.shell;
    entries.push_back({owner.shell_surface, owner.generation, owner.node, entry.slot_x,
      entry.slot_y, entry.content_width, entry.content_height, entry.width, entry.height});
  }
  return entries;
}

std::array<double, 2> MirrorRecords::content_shift(int handle) {
  const auto* owner = owners_.get(handle);
  return owner ? std::array{owner->shift_x, owner->shift_y} : std::array{0.0, 0.0};
}

std::array<double, 2> MirrorRecords::shift_content(int handle, double x, double y) {
  auto& owner = owners_[handle];
  const std::array delta{x - owner.shift_x, y - owner.shift_y};
  owner.shift_x = x;
  owner.shift_y = y;
  return delta;
}

void MirrorRecords::stage_scroll_event(int owner, double x, double y) {
  const auto at = writers_by_owner_.find(owner);
  if (at == writers_by_owner_.end()) return;
  for (int handle : at->second) {
    auto& writer = writers_[handle];
    writer.offset = writer.horizontal ? x : y;
    writer.pending = true;
  }
}

bool MirrorRecords::append_shell_offset_write(int handle, double x, double y, bool presented,
                                             bool sampled, double sample, double start,
                                             std::vector<double>& write) {
  const auto* owner = owners_.get(handle);
  if (!owner || !owner->current) return false;
  const auto& slots = allocations_[owner->current].slots;
  write.insert(write.end(), {slots[presented ? 9 : 3], presented ? -1 : slots[6],
    presented ? -1 : slots[10], double(sampled),
    slots[0], x, slots[1], y, slots[7], owner->shift_x, slots[8], owner->shift_y});
  if (!presented)
    write.insert(write.end(), {slots[4], sampled ? sample : -1, slots[5], sampled ? start : -1,
      slots[kPointerTime], -1});
  return true;
}

std::shared_ptr<MirrorRecords::Motion> MirrorRecords::shell_motion(int handle) {
  auto& motion = owners_[handle].motion;
  if (!motion) motion = std::make_shared<Motion>();
  return motion;
}

void MirrorRecords::set_refresh_hold(int handle, bool holding) {
  if (auto* owner = owners_.get(handle); owner && owner->shell) owner->state[0] = holding;
}

void MirrorRecords::set_refresh_progress(int handle, double progress) {
  if (auto* owner = owners_.get(handle); owner && owner->shell)
    owner->state[1] = progress > 0 ? progress : 0;
}

void MirrorRecords::record_refresh_release(int handle, const std::array<double, 7>& release) {
  auto* owner = owners_.get(handle);
  if (!owner || !owner->shell) return;
  auto& state = owner->state;
  state[2]++;
  state[3] += release[6] != 0;
  state[4] = 1;
  std::copy(release.begin(), release.end(), state.begin() + 5);
}

void MirrorRecords::set_edge_effect(int handle, const std::optional<edge_effect::State>& effect) {
  auto* owner = owners_.get(handle);
  if (!owner || !owner->shell) return;
  owner->state[12] = effect.has_value();
  if (!effect) return;
  const std::array values{double(effect->edge), effect->progress, effect->overscroll_x,
    effect->overscroll_y, effect->raw_x, effect->raw_y, double(effect->releasing),
    effect->spring_velocity_x, effect->spring_velocity_y, effect->spring_last_time};
  std::copy(values.begin(), values.end(), owner->state.begin() + 13);
}

int MirrorRecords::owner_handle(std::u16string surface, double generation, double node) {
  auto key = std::make_tuple(surface, generation, node);
  const auto at = keys_.find(key);
  if (at != keys_.end()) return at->second;
  const int handle = owners_.create();
  auto& owner = owners_[handle];
  owner.surface = std::move(surface);
  owner.generation = generation;
  owner.node = node;
  keys_.emplace(std::move(key), handle);
  return handle;
}

std::array<double, 2> MirrorRecords::refresh_presentation(
    const Owner& owner, int platform, double offset, double scale) {
  const auto* entry = owner.shell.get();
  if (!entry || !entry->refresh_present || !entry->refresh_enabled || entry->horizontal) return {0, 0};
  const bool holding = owner.state[0] != 0 || entry->refreshing;
  const ScrollPersonality personality(platform == PEACH_PERSONALITY_ANDROID
      ? PEACH_PERSONALITY_ANDROID : PEACH_PERSONALITY_IOS);
  const double title = std::isnan(entry->refresh_title_font_size) ? 12 : entry->refresh_title_font_size;
  const double threshold = refresh_trigger_threshold(personality, entry->height,
      entry->refresh_has_title, title, entry->refresh_has_title ? scale : 1);
  const double minimum = scroll_start_offset(platform, entry->refresh_base_top_inset);
  const double over = jmax(owner.state[1] * threshold, minimum - offset);
  return {double(holding), holding ? 1 : over > 0 ? jmin(1.5, over / threshold) : 0};
}

double MirrorRecords::command(int op, double a, double b, double c, double d, double e,
                              std::vector<double>& buffer) {
  switch (op) {
    case 40: {
      const auto surface = d > 0 ? owners_[int(d)].surface : mirror_text(buffer, 0, c);
      return owner_handle(surface, a, b);
    }
    case 41: {
      if (b == 0) return owners_[a].current;
      const auto at = active_.find({int(b), int(a)});
      return at == active_.end() ? 0 : at->second;
    }
    case 42: {
      const auto key = std::make_pair(int(b), int(a));
      const auto at = active_.find(key);
      auto id = mirror_text(buffer, kSlotCount, c);
      if (at != active_.end()) {
        if (b != 0) return at->second;
        auto& current = allocations_[at->second];
        if (current.id == id) {
          std::copy_n(buffer.begin(), kSlotCount, current.slots.begin());
          owners_[a].current = at->second;
          return at->second;
        }
        allocations_.release(at->second);
      }
      const int handle = allocations_.create();
      auto& allocation = allocations_[handle];
      allocation.owner = a; allocation.runtime = b;
      allocation.id = std::move(id);
      std::copy_n(buffer.begin(), kSlotCount, allocation.slots.begin());
      active_[key] = handle;
      owners_[a].current = handle;
      return handle;
    }
    case 43: return retire(a, b);
    case 44:
      for (const auto& [key, handle] : active_)
        if (key.first == int(a)) allocations_[handle].live = false;
      break;
    case 45:
      if (const auto at = active_.find({int(b), int(a)}); at != active_.end())
        allocations_[at->second].live = true;
      break;
    case 46: {
      std::vector<int> removed;
      for (const auto& [key, handle] : active_)
        if (key.first == int(a) && !allocations_[handle].live) removed.push_back(key.second);
      for (int owner : removed) retire(owner, a);
      return removed.size();
    }
    case 47: snapshot(a, buffer); return buffer.size();
    case 48: {
      const auto id = mirror_text(buffer, 0, d);
      const auto at = retired_.find({int(b), id});
      if (at == retired_.end()) return 0;
      const auto& allocation = allocations_[at->second];
      if (!allocation.published || allocation.owner != int(a) || allocation.slots[0] != c) return 0;
      const int handle = at->second;
      buffer.assign(allocation.slots.begin(), allocation.slots.end());
      retired_.erase(at);
      allocations_.release(handle);
      erase_unused(a);
      return 1;
    }
    case 49: {
      std::vector<double> handles;
      const auto surface = owners_[b].surface;
      for (const auto& [key, handle] : retired_) {
        auto& allocation = allocations_[handle];
        if (key.first != int(a) || owners_[allocation.owner].surface != surface || allocation.published) continue;
        if (c) allocation.published = true;
        handles.push_back(handle);
      }
      buffer = std::move(handles);
      return buffer.size();
    }
    case 50: {
      const auto surface = owners_[a].surface;
      const auto previous = generations_.find(surface);
      if (previous != generations_.end() && b < previous->second) return 0;
      const size_t length = size_t(c);
      if (length > buffer.size()) return 0;
      constexpr size_t header = 5, slot_count = kSlotCount;
      const auto whole = [](double value, size_t limit) {
        return value >= 0 && value <= limit && std::floor(value) == value;
      };
      for (size_t at = 0; at < length;) {
        const auto* row = buffer.data() + at;
        if (length - at < header + slot_count + ShellEntry::kRecordSize ||
            !whole(row[0], length - at) || !whole(row[1], INT32_MAX) ||
            !whole(row[4], length - at - header - slot_count - ShellEntry::kRecordSize))
          return 0;
        const size_t facts_at = header + slot_count + size_t(row[4]);
        if (row[0] < facts_at + ShellEntry::kRecordSize) return 0;
        const auto* facts = row + facts_at;
        const double snap_count = facts[ShellEntry::kSnapCount];
        if ((snap_count != -1 && !whole(snap_count, length - at)) ||
            !std::isfinite(facts[ShellEntry::kRefreshBaseTopInset]) ||
            !std::isfinite(facts[ShellEntry::kRefreshProgressViewOffset]) ||
            row[0] != facts_at + ShellEntry::kRecordSize + std::max(0.0, snap_count))
          return 0;
        at += size_t(row[0]);
      }
      owners_.forEach([&](Owner& owner) { if (owner.surface == surface) owner.seen = false; });
      generations_[surface] = b;
      for (size_t at = 0; at < length;) {
        auto* row = buffer.data() + at;
        const size_t id_length = size_t(row[4]);
        const int handle = owner_handle(surface, b, row[1]);
        auto& owner = owners_[handle];
        if (!owner.shell) {
          owner.shift_x = row[2]; owner.shift_y = row[3];
          owner.order = next_order_++;
        }
        owner.seen = true;
        owner.shell_surface = int(a);
        auto* facts = row + header + slot_count + id_length;
        facts[36] = handle;
        auto entry = ShellEntry::read(facts);
        std::vector<double> slots(row + header, facts);
        entry.allocation = command(42, handle, 0, id_length, 0, 0, slots);
        owner.shell = std::make_unique<ShellEntry>(std::move(entry));
        at += size_t(row[0]);
      }
      std::vector<int> removed;
      for (const auto& [key, handle] : keys_) {
        const auto& owner = owners_[handle];
        if (owner.shell && owner.surface == surface && !owner.seen) removed.push_back(handle);
      }
      for (int handle : removed) remove_shell(handle);
      presentation_cache_.erase(surface);
      ++presentation_revision_;
      return 1;
    }
    case 53: {
      // the shell copy outlives a tenant retire that already cleared current
      const auto at = active_.find({0, int(a)});
      if (!owners_[a].shell || at == active_.end() ||
          allocations_[at->second].id != mirror_text(buffer, 0, b)) return 0;
      remove_shell(a);
      return 1;
    }
    case 54: {
      const auto matches = shell_at(a, b, c);
      buffer.assign(matches.begin(), matches.end());
      return buffer.size();
    }
    case 55: {
      const auto* owner = owners_.get(a);
      if (!owner || !owner->current) return 0;
      const auto& slots = allocations_[owner->current].slots;
      const int flags = b;
      std::array<double, 16> input{};
      std::copy_n(buffer.begin(), std::min(buffer.size(), input.size()), input.begin());
      buffer = {slots[flags & 2 ? 9 : 3], 0,
        slots[0], input[0], slots[1], input[1],
        slots[7], flags & 16 ? input[10] : owner->shift_x,
        slots[8], flags & 16 ? input[11] : owner->shift_y};
      if (flags & 1) buffer.insert(buffer.end(), {slots[2], input[2]});
      if (!(flags & 2)) {
        if ((flags & 8) || input[7] != input[1])
          buffer.insert(buffer.end(), {slots[6], flags & 8 ? input[6] : 0});
        buffer.insert(buffer.end(), {slots[4], input[4], slots[5], input[5], slots[10], flags & 4 ? 0 : input[8]});
        buffer.insert(buffer.end(), {slots[kPointerTime], input[12],
          slots[kPointerOriginX], input[13], slots[kPointerOriginY], input[14],
          slots[kPhase], input[15]});
      }
      buffer[1] = buffer.size() - 2;
      return 1;
    }
    case 58: {
      const auto& owner = owners_[a];
      const auto& state = owner.state;
      if (b == 0) buffer.assign(state.begin(), state.end());
      else {
        const auto refresh = refresh_presentation(owner, int(c), d, e);
        buffer.assign(refresh.begin(), refresh.end());
      }
      if (b == 2) buffer.insert(buffer.end(), state.begin() + 12, state.begin() + 23);
      break;
    }
    case 60: {
      std::vector<int> owners;
      for (auto at = active_.begin(); at != active_.end();) {
        if (at->first.first != int(a)) { ++at; continue; }
        auto& owner = owners_[at->first.second];
        if (owner.current == at->second) owner.current = 0;
        owners.push_back(at->first.second);
        allocations_.release(at->second);
        at = active_.erase(at);
      }
      for (auto at = retired_.begin(); at != retired_.end();) {
        if (at->first.first != int(a)) { ++at; continue; }
        owners.push_back(allocations_[at->second].owner);
        allocations_.release(at->second);
        at = retired_.erase(at);
      }
      std::sort(owners.begin(), owners.end());
      owners.erase(std::unique(owners.begin(), owners.end()), owners.end());
      for (int owner : owners) erase_unused(owner);
      break;
    }
    case 61:
      for (const auto& [key, handle] : retired_)
        if (handle == int(a)) { allocations_[handle].published = true; break; }
      break;
    case 62: {
      const auto current = owners_[a].current;
      return current ? allocations_[current].slots[int(b)] : -1;
    }
    case 63: {
      const int owner = int(a);
      const int handle = writers_.create(ScrollWriter{owner, b != 0});
      writers_by_owner_[owner].push_back(handle);
      return handle;
    }
    case 64: {
      const int handle = int(a);
      const int owner = writers_[handle].owner;
      auto at = writers_by_owner_.find(owner);
      std::erase(at->second, handle);
      writers_.release(handle);
      if (at->second.empty()) {
        writers_by_owner_.erase(at);
        erase_unused(owner);
      }
      break;
    }
    case 65: {
      auto* writer = writers_.get(int(a));
      if (!writer) return NAN;
      if (!b) return writer->offset;
      return std::exchange(writer->pending, false) ? writer->offset : NAN;
    }
    case 66: {
      if (b == 1) {
        double first = INFINITY, last = -1;
        for (int handle : shell_handles()) {
          const auto& e = *owners_[handle].shell;
          if (!e.app_surface) continue;
          first = std::min({first, e.slot_x, e.slot_y, e.slot_displacement_y});
          last = std::max({last, e.slot_x, e.slot_y, e.slot_displacement_y});
        }
        return last >= first ? first * 16777216.0 + (last + 1.0) : 0.0;
      }
      if (b == 2) {
        const auto cell = [&](double slot) {
          return slot < c || slot > d ? NAN : buffer[size_t(slot - c)];
        };
        const int platform = int(a);
        const double scale = e;
        std::vector<double> presentation;
        for (int handle : shell_handles()) {
          const auto& owner = owners_[handle];
          const auto& e = *owner.shell;
          if (!e.app_surface) continue;
          const double y = cell(e.slot_y);
          const auto refresh = refresh_presentation(owner, platform, y, scale);
          presentation.insert(presentation.end(), {double(owner.shell_surface), owner.generation, owner.node,
              cell(e.slot_x), y, cell(e.slot_displacement_y), refresh[0], refresh[1]});
          presentation.insert(presentation.end(), owner.state.begin() + 12, owner.state.begin() + 23);
        }
        buffer.swap(presentation);
        return buffer.size();
      }
      buffer.clear();
      std::vector<double> slot_values;
      for (int handle : shell_handles(int(a))) {
        const auto& owner = owners_[handle];
        const auto& e = *owner.shell;
        snapshot(int(e.allocation), slot_values);
        buffer.insert(buffer.end(), {double(slot_values.size()), e.x, e.y, e.width, e.height,
          e.content_width, e.content_height, e.min_zoom, e.max_zoom, double(e.horizontal),
          double(e.scroll_enabled), e.parent, owner.shift_x, owner.shift_y});
        buffer.insert(buffer.end(), slot_values.begin(), slot_values.end());
      }
      return buffer.size();
    }
    case 67: return owners_[a].shell != nullptr;
    case 68: {
      const auto* entry = owners_[a].shell.get();
      if (!entry) return 0;
      buffer = {entry->slot_x, entry->slot_y};
      return 1;
    }
    case 69: {
      buffer.clear();
      for (int handle : shell_handles()) {
        const auto& owner = owners_[handle];
        if (owner.shell_surface != a || owner.generation != b) continue;
        const auto& entry = *owner.shell;
        const auto& allocation = allocations_[int(entry.allocation)];
        buffer.insert(buffer.end(), {owner.node, entry.allocation});
        buffer.insert(buffer.end(), allocation.slots.begin(), allocation.slots.begin() + kPointerTime);
      }
      return buffer.size();
    }
    default: peach_fatal("unknown scroll mirror record command");
  }
  return 0;
}

}  // namespace peach::scroll
