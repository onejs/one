#include "image_cache.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <type_traits>

namespace peach_image {

ImageCache& image_cache() {
  static ImageCache cache;
  return cache;
}

int ImageCache::find(std::string_view key) const {
  if (key.empty()) return 0;
  const auto it = ids_.find(key);
  return it == ids_.end() ? 0 : it->second;
}

int ImageCache::intern(const std::string& key) {
  if (key.empty()) return 0;
  if (const int id = find(key)) return id;
  int id;
  if (free_keys_.empty()) {
    id = static_cast<int>(keys_.size());
    keys_.emplace_back();
  } else {
    id = free_keys_.back();
    free_keys_.pop_back();
    keys_[id] = Key{};
  }
  keys_[id].text = key;
  ids_.emplace(key, id);
  return id;
}

void ImageCache::maybe_free(int id) {
  if (!id) return;
  Key& k = keys_[id];
  if (k.in_cache || k.in_pending || k.indexed || !k.holders.empty() || k.picture_refs > 0)
    return;
  ids_.erase(k.text);
  k = Key{};
  free_keys_.push_back(id);
}

// keys by each '#'-delimited prefix and the whole key, so a draw finds a
// source's other buckets without scanning the stores
void ImageCache::index(int id, bool add) {
  Key& k = keys_[id];
  if (k.indexed == add) return;
  k.indexed = add;
  const auto file = [&](auto& map, std::string_view prefix) {
    auto it = map.find(prefix);
    if (add) {
      if (it == map.end()) it = map.emplace(std::string(prefix), std::vector<int>{}).first;
      it->second.push_back(id);
    } else if (it != map.end()) {
      auto& ids = it->second;
      ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
      if (ids.empty()) map.erase(it);
    }
  };
  const std::string_view text = k.text;
  for (size_t end = text.find('#');; end = text.find('#', end + 1)) {
    file(prefixes_, end == std::string_view::npos ? text : text.substr(0, end));
    if (end == std::string_view::npos) break;
  }
  if (const size_t source = text.find('\0'); source != std::string_view::npos)
    file(header_sources_, text.substr(0, source));
}

void ImageCache::unhold(int id, int node_id) {
  auto& holders = keys_[id].holders;
  holders.erase(std::remove(holders.begin(), holders.end(), node_id), holders.end());
}

void ImageCache::track(int node_id, Node& node, int key, int request) {
  const int old_key = node.key;
  const int old_request = node.request;
  if (old_key == key && old_request == request) return;
  for (const int old : {old_key, old_request})
    if (old && old != key && old != request) unhold(old, node_id);
  for (const int add : {key, request}) {
    if (!add || add == old_key || add == old_request) continue;
    auto& holders = keys_[add].holders;
    if (std::find(holders.begin(), holders.end(), node_id) == holders.end())
      holders.push_back(node_id);
  }
  node.key = key;
  node.request = request;
  maybe_free(old_key);
  maybe_free(old_request);
}

int ImageCache::node_hold(int node_id, const std::string& key, bool cached, bool has_image) {
  Node& node = nodes_[node_id];
  const int id = intern(key);
  track(node_id, node, id, node.request);
  node.token = cached && id && keys_[id].in_cache ? keys_[id].cache.token : 0;
  node.has_image = has_image;
  node.held_uri = has_image ? node.load.uri : std::nullopt;
  maybe_free(id);
  return node.has_image || node.key || node.request || node.queued || node.failed || node.deferred_token;
}

const HeldImage* ImageCache::held_image(int id) const {
  const auto node = nodes_.find(id);
  return node == nodes_.end() ? nullptr : node->second.heldImage.get();
}

void ImageCache::set_held_image(int id, std::shared_ptr<const HeldImage> image) {
  if (image) {
    auto& slot = nodes_[id].heldImage;
    if (slot != image) {
      slot = std::move(image);
      ++held_image_epoch_;
    }
  } else if (auto node = nodes_.find(id); node != nodes_.end() && node->second.heldImage) {
    node->second.heldImage.reset();
    ++held_image_epoch_;
  }
}

std::vector<int> ImageCache::held_image_nodes() const {
  std::vector<int> ids;
  for (const auto& [id, node] : nodes_) if (node.heldImage) ids.push_back(id);
  return ids;
}

uint32_t ImageCache::active_load(int id) const {
  const auto found = nodes_.find(id);
  return found == nodes_.end() ? 0 : found->second.activeLoad;
}

void ImageCache::set_active_load(int id, uint32_t load) {
  if (load) nodes_[id].activeLoad = load;
  else if (auto found = nodes_.find(id); found != nodes_.end()) found->second.activeLoad = 0;
}

const ImageLoadState& ImageCache::load_state(int id) const {
  static const ImageLoadState empty;
  const auto node = nodes_.find(id);
  return node == nodes_.end() ? empty : node->second.load;
}
ImageLoadCheckpoint ImageCache::load_checkpoint() const {
  ImageLoadCheckpoint out;
  out.serial = load_token_serial_;
  out.queue_serial = queue_serial_;
  out.queued.assign(queued_.begin(), queued_.end());
  out.deferred_serial = deferred_serial_;
  out.deferred.assign(deferred_.begin(), deferred_.end());
  out.failed.assign(failed_nodes_.begin(), failed_nodes_.end());
  for (const auto& [id, node] : nodes_) out.loads.emplace_back(id, node.load);
  out.painted.assign(painted_order_.begin(), painted_order_.end());
  return out;
}
void ImageCache::load_restore(const ImageLoadCheckpoint& checkpoint) {
  for (const int id : failed_nodes_) nodes_[id].failed = false;
  failed_nodes_.clear();
  for (const auto& [token, id] : queued_) { nodes_[id].queued = false; nodes_[id].queue_token = 0; }
  queued_.clear();
  queued_count_ = 0;
  take_deferred();
  load_token_serial_ = std::max(load_token_serial_, checkpoint.serial);
  for (const auto& [id, load] : checkpoint.loads) {
    auto& node = nodes_[id];
    node.load = load;
    track(id, node, node.key, load.request_key ? intern(*load.request_key) : 0);
  }
  painted_order_.assign(checkpoint.painted.begin(), checkpoint.painted.end());
  painted_.clear();
  painted_.insert(checkpoint.painted.begin(), checkpoint.painted.end());
  ++painted_generation_;
  queue_serial_ = std::max(queue_serial_, checkpoint.queue_serial);
  for (const auto& [token, id] : checkpoint.queued) {
    auto& node = nodes_[id];
    node.queued = true;
    node.queue_token = token;
    queued_.emplace(token, id);
  }
  queued_count_ = queued_.size();
  deferred_serial_ = std::max(deferred_serial_, checkpoint.deferred_serial);
  for (const auto& [token, id] : checkpoint.deferred) {
    nodes_[id].deferred_token = token;
    deferred_.emplace(token, id);
  }
  for (const int id : checkpoint.failed) {
    auto& node = nodes_[id];
    node.failed = true;
    node.failure = failed_nodes_.insert(failed_nodes_.end(), id);
  }
}
bool ImageCache::load_source_current(int id, const std::string& source) const {
  return load_state(id).source_key == source;
}
void ImageCache::load_source(int id, std::string uri, std::string source, std::optional<std::string> file) {
  auto& node = nodes_[id];
  node.painted_generation = 0;
  auto& load = node.load;
  load.uri = std::move(uri); load.source_key = std::move(source); load.file_source_key = std::move(file);
  load.started = load.ended = false;
}
void ImageCache::load_clear_source(int id) {
  auto& node = nodes_[id];
  node.painted_generation = 0;
  auto& load = node.load;
  load.uri.reset(); load.source_key.reset(); load.started = load.ended = false;
}
bool ImageCache::load_invalidate(int id) {
  auto& node = nodes_[id];
  node.load.token = ++load_token_serial_;
  node.load.request_key.reset(); node.load.failed_key.reset();
  track(id, node, node.key, 0);
  return node.key || node.request || node.queued || node.failed || node.deferred_token;
}
ImageRequestToken ImageCache::load_ensure(int id, const std::string& key) {
  const bool changed = load_state(id).request_key != key;
  if (changed) { load_invalidate(id); nodes_[id].load.request_key = key; }
  auto& node = nodes_[id];
  const int request = intern(key);
  track(id, node, node.key, request); maybe_free(request);
  return {node.load.token.value_or(0), changed, bool(node.key || node.request || node.queued || node.failed)};
}
ImageAcquisition ImageCache::load_acquire(int id, const ImageAcquireInput& input) {
  auto& node = nodes_[id];
  ImageAcquisition out;
  const auto& load = node.load;
  out.source = load.uri && load.uri->rfind("file://", 0) == 0 && load.file_source_key
      ? *load.file_source_key : load.source_key.value_or("");
  out.request = image_requests().request(out.source, input.width, input.height, input.request_scale,
      input.native_scale, input.resize_mode, input.source_rect, !ImageRequests::svg_uri(out.source));
  node.detached = input.detached;
  if (input.context && !input.prewarm && !input.detached && !input.recording)
    node_mark(id, in_paint_ && paint_owner_ ? paint_owner_ : input.owner);
  const bool offscreen = input.detached || input.recording || input.prewarm ||
      (!input.context && input.parent && !node_reached(id));
  if (offscreen) out.flags |= kAcquireOffscreen;
  const bool same = node.key && keys_[node.key].text == out.request.cache_key;
  if (node.has_image && same) {
    if (!offscreen) touch_cache(out.request.cache_key);
    if (node_entry(id) && (!offscreen ||
        (input.recording && !input.detached && !input.prewarm))) {
      out.flags |= kAcquireKeep | kAcquireTracked;
      return out;
    }
    out.flags |= kAcquireClear;
    node_hold(id, "", false, false);
    if (offscreen && load.ended) {
      out.flags |= kAcquireWait;
      if (node.has_image || node.key || node.request || node.queued || node.failed) out.flags |= kAcquireTracked;
      return out;
    }
  }
  if (node.has_image && node.key && !same &&
      (node.held_uri != load.uri || !node_entry(id))) {
    out.flags |= kAcquireClear | kAcquireClearUri;
    node_hold(id, "", false, false);
  }
  const auto token = load_ensure(id, out.request.cache_key);
  out.token = token.token;
  if (token.changed) out.flags |= kAcquireChanged;
  if (token.tracked) out.flags |= kAcquireTracked;
  return out;
}
bool ImageCache::load_current(int id, double token, const std::string& key, const std::string& uri) const {
  const auto& state = load_state(id);
  return state.token == token && state.request_key == key && state.uri == uri;
}
bool ImageCache::load_event_current(int id, const std::string& uri, const std::optional<std::string>& source) const {
  const auto& state = load_state(id);
  return state.uri == uri && state.source_key == source;
}
std::pair<bool, std::optional<std::string>> ImageCache::load_start(int id) {
  auto& state = nodes_[id].load;
  if (state.started) return {false, {}};
  state.started = true;
  return {true, state.uri};
}
std::pair<bool, std::optional<std::string>> ImageCache::load_end(int id) {
  auto& state = nodes_[id].load;
  if (state.ended) return {false, {}};
  state.ended = true;
  return {true, state.uri};
}
bool ImageCache::load_retry_file(int id) {
  auto& state = nodes_[id].load;
  if (!state.failed_key || !state.uri || state.uri->rfind("file://", 0) != 0) return false;
  state.failed_key.reset();
  return true;
}
void ImageCache::load_fail(int id, std::string key) {
  auto& node = nodes_[id];
  node.load.failed_key = std::move(key);
  if (!node.failed) {
    node.failed = true;
    node.failure = failed_nodes_.insert(failed_nodes_.end(), id);
  }
}
void ImageCache::clear_failure(Node& node) {
  if (!node.failed) return;
  failed_nodes_.erase(node.failure);
  node.failed = false;
}
void ImageCache::load_unfail(int id) {
  const auto node = nodes_.find(id);
  if (node != nodes_.end()) clear_failure(node->second);
}
std::vector<int> ImageCache::failed_nodes() const {
  return {failed_nodes_.begin(), failed_nodes_.end()};
}
size_t ImageCache::failed_uri_count() const {
  std::unordered_set<std::string_view> uris;
  for (const int id : failed_nodes_) {
    const auto& load = load_state(id);
    if (load.uri && load.failed_key) uris.insert(*load.uri);
  }
  return uris.size();
}
void ImageCache::load_clear_file(int id) { nodes_[id].load.file_source_key.reset(); }

int ImageCache::load_flags(int id) const {
  const auto& load = load_state(id);
  const bool live = load.uri && (load.uri->rfind("live:", 0) == 0 || load.uri->rfind("snapshot:", 0) == 0);
  return (load.started ? kLoadStarted : 0) | (load.ended ? kLoadEnded : 0) |
      (load.request_key ? kLoadRequested : 0) |
      (load.request_key && load.failed_key == load.request_key ? kLoadFailed : 0) |
      (live ? kLoadLive : 0);
}

std::optional<double> ImageCache::load_held_token(int id) const {
  const auto it = nodes_.find(id);
  if (it == nodes_.end() || !it->second.request || it->second.request != it->second.key)
    return std::nullopt;
  return it->second.load.token;
}

CacheRows ImageCache::rows() const {
  CacheRows out;
  out.total = count();
  std::unordered_map<std::string, int> sources;
  const auto describe = [&](int id, bool pending) {
    CacheRow row;
    row.pending = pending;
    std::string source;
    bool ambiguous = false;
    for (const int node_id : keys_[id].holders) {
      const auto node = nodes_.find(node_id);
      if (node == nodes_.end()) continue;
      const auto& load = node->second.load;
      const auto bound = load.file_source_key ? load.file_source_key : load.source_key;
      if (!bound) continue;
      if (source.empty()) source = *bound;
      else if (source != *bound) { ambiguous = true; break; }
    }
    if (!source.empty() && !ambiguous) {
      row.request = ImageRequests::prefetch(source, keys_[id].text);
      if (row.request) {
        const auto [it, inserted] = sources.emplace(source, static_cast<int>(sources.size()));
        row.source = it->second;
      }
    }
    out.rows.push_back(std::move(row));
  };
  for (const int id : cache_order_) {
    if (out.rows.size() == 64) break;
    describe(id, false);
  }
  for (const int id : pending_order_) {
    if (out.rows.size() == 64) break;
    describe(id, true);
  }
  return out;
}

void ImageCache::node_set_detached(int node_id, bool detached) {
  nodes_[node_id].detached = detached;
}

bool ImageCache::node_detached(int node_id) const {
  const auto it = nodes_.find(node_id);
  return it != nodes_.end() && it->second.detached;
}

void ImageCache::node_mark(int node_id, int owner) {
  mark(nodes_[node_id], owner);
}

void ImageCache::mark(Node& node, int owner) {
  if (owner < 0) owner = in_paint_ ? paint_owner_ : node.owner;
  node.reached = true;
  if (owner) node.owner = owner;
  node.has_serial = true;
  node.serial = paint_serial_;
  node.has_step = true;
  node.step = ++paint_step_;
}

void ImageCache::node_clear(int node_id) {
  const auto it = nodes_.find(node_id);
  if (it == nodes_.end()) return;
  it->second.reached = false;
  it->second.owner = 0;
  it->second.has_serial = false;
}

// an image is on screen while a live recorded picture draws it, or when a
// paint drew it no earlier than its surface's last finished full paint: a
// partial paint redraws only its damage, so the images outside it are still
// the last full paint's pixels
bool ImageCache::reached(Node& node) {
  if (!node.reached || node.detached) return false;
  if (node.key && keys_[node.key].picture_refs > 0) return true;
  if (node.owner && node.has_serial) {
    if (in_paint_ && node.owner == paint_owner_ && node.serial == paint_serial_) return true;
    const auto full = full_serial_.find(node.owner);
    if (full != full_serial_.end() && node.serial < full->second) {
      node.reached = false;
      return false;
    }
  }
  return true;
}

bool ImageCache::node_reached(int node_id) {
  const auto it = nodes_.find(node_id);
  return it != nodes_.end() && reached(it->second);
}

bool ImageCache::node_reached_flag(int node_id) const {
  const auto it = nodes_.find(node_id);
  return it != nodes_.end() && it->second.reached;
}

bool ImageCache::node_queue(int node_id) {
  auto& node = nodes_[node_id];
  clear_failure(node);
  if (node.queued) return false;
  node.queued = true;
  node.queue_token = ++queue_serial_;
  queued_.emplace(node.queue_token, node_id);
  queued_count_ = queued_.size();
  return true;
}

bool ImageCache::node_set_queued(int node_id, bool queued) {
  if (queued) {
    node_queue(node_id);
    return true;
  }
  const auto it = nodes_.find(node_id);
  if (it == nodes_.end()) return false;
  auto& node = it->second;
  if (node.queued) {
    queued_.erase(node.queue_token);
    node.queued = false;
    node.queue_token = 0;
    queued_count_ = queued_.size();
  }
  return node.has_image || node.key || node.request || node.failed || node.deferred_token;
}

std::optional<std::pair<uint64_t, int>> ImageCache::queued_next(uint64_t after) const {
  const auto next = queued_.upper_bound(after);
  if (next == queued_.end()) return std::nullopt;
  return *next;
}

void ImageCache::node_defer(int id) {
  auto& node = nodes_[id];
  if (node.deferred_token) return;
  node.deferred_token = ++deferred_serial_;
  deferred_.emplace(node.deferred_token, id);
}

bool ImageCache::node_deferred(int id) const {
  const auto node = nodes_.find(id);
  return node != nodes_.end() && node->second.deferred_token;
}

std::vector<int> ImageCache::take_deferred() {
  std::vector<int> pending;
  pending.reserve(deferred_.size());
  for (const auto& [token, id] : deferred_) {
    nodes_.at(id).deferred_token = 0;
    pending.push_back(id);
  }
  deferred_.clear();
  return pending;
}

void ImageCache::node_release(int node_id) {
  node_set_queued(node_id, false);
  load_unfail(node_id);
  const auto it = nodes_.find(node_id);
  if (it == nodes_.end()) return;
  deferred_.erase(it->second.deferred_token);
  track(node_id, it->second, 0, 0);
  nodes_.erase(it);
}

// only a draw stamps an entry: a size read or a prefetch is a plain touch
int ImageCache::node_draw(int node_id, bool recording, bool touch) {
  const auto it = nodes_.find(node_id);
  if (it == nodes_.end() || !it->second.key) return 0;
  Node& node = it->second;
  Key& k = keys_[node.key];
  if (touch) {
    if (!k.in_cache) return 0;
    k.cache.touch = ++touch_serial_;
    cache_order_.splice(cache_order_.end(), cache_order_, k.cache.order);
    if (!node.has_image || k.cache.token != node.token) return 0;
  }
  if (node.detached) return 1;
  if (node.painted_generation != painted_generation_) {
    if (const auto& source = node.load.source_key; source && !painted_.count(*source)) {
      painted_.insert(*source);
      painted_order_.push_back(*source);
      if (painted_order_.size() > 20000) {
        painted_.erase(painted_order_.front());
        painted_order_.pop_front();
        ++painted_generation_;
      }
    }
    node.painted_generation = painted_generation_;
  }
  if (recording && recording_picture()) picture_recordings_.back().insert(node.key);
  if (!in_paint_ || recording) return 2;
  mark(node, paint_owner_);
  if (k.in_cache) {
    k.cache.paint_owner = paint_owner_;
    k.cache.stamped = paint_owner_ != 0;
    k.cache.paint_serial = paint_serial_;
    k.cache.drawn_by = node_id;
  }
  return 2;
}

void ImageCache::paint_begin(int owner, bool full) {
  ++paint_serial_;
  paint_owner_ = owner;
  paint_full_ = full;
  in_paint_ = true;
  if (full) ++full_paints_;
  else ++partial_paints_;
}

void ImageCache::paint_resume(bool full) {
  if (full && !paint_full_) {
    if (partial_paints_ > 0) --partial_paints_;
    ++full_paints_;
  }
  paint_full_ = full;
  in_paint_ = true;
}

bool ImageCache::paint_end() {
  in_paint_ = false;
  if (!paint_full_ || !paint_owner_) return false;
  full_serial_[paint_owner_] = paint_serial_;
  return true;
}

void ImageCache::picture_use(const std::string& key) {
  const int id = cached_entry(key);
  if (!id) return;
  if (recording_picture()) {
    picture_recordings_.back().insert(id);
    return;
  }
  if (!in_paint_) return;
  auto& entry = keys_[id].cache;
  entry.paint_owner = paint_owner_;
  entry.stamped = paint_owner_ != 0;
  entry.paint_serial = paint_serial_;
}

void ImageCache::picture_begin() { picture_recordings_.emplace_back(); }

void ImageCache::picture_end(int host) {
  auto keys = std::move(picture_recordings_.back());
  picture_recordings_.pop_back();
  if (!host) return;
  if (keys.empty()) {
    picture_release(host);
    return;
  }
  if (recording_picture())
    picture_recordings_.back().insert(keys.begin(), keys.end());
  for (const int key : keys) ++keys_[key].picture_refs;
  const auto existing = pictures_.find(host);
  if (existing != pictures_.end()) {
    for (const int key : existing->second.keys) {
      --keys_[key].picture_refs;
      maybe_free(key);
    }
  }
  pictures_.insert_or_assign(host, Picture{std::move(keys)});
}

void ImageCache::picture_replay(int host) {
  const auto found = pictures_.find(host);
  if (found == pictures_.end() || !in_paint_ || !paint_owner_) return;
  auto& picture = found->second;
  picture.owner = paint_owner_;
  picture.serial = paint_serial_;
  if (recording_picture())
    picture_recordings_.back().insert(picture.keys.begin(), picture.keys.end());
}

void ImageCache::picture_release(int host) {
  const auto found = pictures_.find(host);
  if (found == pictures_.end()) return;
  for (const int key : found->second.keys) {
    --keys_[key].picture_refs;
    maybe_free(key);
  }
  pictures_.erase(found);
}

void ImageCache::unhold_leaf(int id, int slot) {
  std::erase(keys_[id].leaves, slot);
  --keys_[id].picture_refs;
  maybe_free(id);
}

void ImageCache::leaf_begin(int slot) {
  Leaf& leaf = leaves_[slot];
  ++leaf.picture;
  std::erase_if(leaf.keys, [&](const auto& used) {
    if (leaf.picture - used.second <= kLeafPictures) return false;
    unhold_leaf(used.first, slot);
    return true;
  });
  leaf_draw(slot);
}

void ImageCache::leaf_use(int slot, const std::string& key) {
  const auto found = leaves_.find(slot);
  if (found == leaves_.end()) return;
  const int id = intern(key);
  if (found->second.keys.insert_or_assign(id, found->second.picture).second) {
    keys_[id].leaves.push_back(slot);
    ++keys_[id].picture_refs;
  }
}

void ImageCache::leaf_draw(int slot) {
  const auto found = leaves_.find(slot);
  if (found == leaves_.end() || !in_paint_ || !paint_owner_) return;
  found->second.owner = paint_owner_;
  found->second.serial = paint_serial_;
}

void ImageCache::leaf_release(int slot) {
  const auto found = leaves_.find(slot);
  if (found == leaves_.end()) return;
  for (const auto& [id, picture] : found->second.keys) unhold_leaf(id, slot);
  leaves_.erase(found);
}

std::vector<int> ImageCache::offscreen_pictures() const {
  std::vector<int> offscreen;
  for (const auto& [host, picture] : pictures_)
    if (picture.owner == paint_owner_ && picture.serial < paint_serial_)
      offscreen.push_back(host);
  return offscreen;
}

void ImageCache::detach(int id, uint32_t token) {
  if (retire_listener_) retire_listener_(id);
  const std::vector<int> holders = keys_[id].holders;
  for (const int node_id : holders) {
    Node& node = nodes_[node_id];
    if (!node.has_image || node.key != id || node.token != token) continue;
    node.has_image = false;
    node.token = 0;
    node.reached = false;
    node.owner = 0;
    node.has_serial = false;
    track(node_id, node, 0, node.request);
    detached_.push_back(node_id);
  }
}

void ImageCache::remove_cache(int id) {
  Key& k = keys_[id];
  if (k.cache.image && release_image) release_image(k.text, k.cache.image);
  k.cache.image = nullptr;
  cache_order_.erase(k.cache.order);
  k.in_cache = false;
}

void ImageCache::remove_pending(int id) {
  Key& k = keys_[id];
  bytes_ = std::max(0.0, bytes_ - k.pending.bytes);
  pending_order_.erase(k.pending.order);
  k.in_pending = false;
  if (!k.in_cache) index(id, false);
}

void ImageCache::cache_insert(const std::string& key, double bytes, double pixels,
                              bool has_scale, double scale, bool retained,
                              double retained_bytes, void* image, double version, bool scale_present,
                              double intrinsic_width) {
  const int id = intern(key);
  Key& k = keys_[id];
  if (k.in_pending) remove_pending(id);
  auto order = k.cache.order;
  const bool imageChanged = k.cache.image != image;
  if (k.in_cache) {
    bytes_ -= k.cache.bytes;
    detach(id, k.cache.token);
    if (imageChanged && k.cache.image && release_image) release_image(k.text, k.cache.image);
  } else {
    order = cache_order_.insert(cache_order_.end(), id);
  }
  Entry& e = keys_[id].cache;
  e = Entry{};
  e.order = order;
  e.bytes = bytes + retained_bytes;
  e.pixels = pixels;
  e.intrinsic_width = intrinsic_width;
  e.has_scale = has_scale;
  e.scale = scale;
  e.retained = retained;
  e.retained_bytes = retained_bytes;
  e.image = image;
  e.version = version;
  e.scale_present = scale_present;
  if (imageChanged && image && retain_image) retain_image(image);
  e.token = ++token_serial_;
  e.touch = ++touch_serial_;
  keys_[id].in_cache = true;
  index(id, true);
  bytes_ += e.bytes;
}

int ImageCache::cached_entry(std::string_view key) const {
  const int id = find(key);
  return id && keys_[id].in_cache ? id : 0;
}

void ImageCache::pending_insert(const std::string& key, double bytes, bool has_scale,
                                double scale, bool demote_cached) {
  int id = intern(key);
  if (keys_[id].in_cache) {
    if (demote_cached) demote_id(id);
    else drop_cache_id(id);
    id = intern(key);
  }
  Key& k = keys_[id];
  if (k.in_pending) {
    bytes_ -= k.pending.bytes;
    pending_order_.erase(k.pending.order);
  } else {
    index(id, true);
  }
  k.pending = Entry{};
  k.pending.bytes = bytes;
  k.pending.has_scale = has_scale;
  k.pending.scale = scale;
  k.pending.touch = ++touch_serial_;
  k.pending.order = pending_order_.insert(pending_order_.end(), id);
  k.in_pending = true;
  bytes_ += bytes;
}

// release only the device copy and keep the decoded pixels under the budget
bool ImageCache::demote_id(int id) {
  Key& k = keys_[id];
  if (!k.in_cache) return false;
  bytes_ -= k.cache.bytes;
  detach(id, k.cache.token);
  remove_cache(id);
  Key& key = keys_[id];
  if (key.cache.retained) {
    if (key.in_pending) {
      bytes_ -= key.pending.bytes;
      pending_order_.erase(key.pending.order);
    }
    const Entry cached = key.cache;
    key.pending = Entry{};
    key.pending.bytes = cached.retained_bytes;
    key.pending.has_scale = cached.has_scale;
    key.pending.scale = cached.scale;
    key.pending.touch = cached.touch;
    key.pending.order = pending_order_.insert(pending_order_.end(), id);
    key.in_pending = true;
    bytes_ += cached.retained_bytes;
  } else if (!key.in_pending) {
    index(id, false);
  }
  maybe_free(id);
  return true;
}

bool ImageCache::drop_cache_id(int id) {
  if (!keys_[id].in_cache) return false;
  bytes_ -= keys_[id].cache.bytes;
  detach(id, keys_[id].cache.token);
  remove_cache(id);
  if (!keys_[id].in_pending) index(id, false);
  maybe_free(id);
  return true;
}

bool ImageCache::drop_pending_id(int id) {
  if (!keys_[id].in_pending) return false;
  remove_pending(id);
  maybe_free(id);
  return true;
}

bool ImageCache::demote(std::string_view key) {
  const int id = find(key);
  return id && demote_id(id);
}

bool ImageCache::drop_cache(std::string_view key) {
  const int id = find(key);
  return id && drop_cache_id(id);
}

bool ImageCache::drop_pending(std::string_view key) {
  const int id = find(key);
  return id && drop_pending_id(id);
}

void ImageCache::touch_cache(std::string_view key) {
  const int id = find(key);
  if (!id || !keys_[id].in_cache) return;
  Entry& e = keys_[id].cache;
  e.touch = ++touch_serial_;
  cache_order_.splice(cache_order_.end(), cache_order_, e.order);
}

void ImageCache::touch_pending(std::string_view key) {
  const int id = find(key);
  if (!id || !keys_[id].in_pending) return;
  Entry& e = keys_[id].pending;
  e.touch = ++touch_serial_;
  pending_order_.splice(pending_order_.end(), pending_order_, e.order);
}

int ImageCache::node_entry(int node_id) const {
  const auto it = nodes_.find(node_id);
  if (it == nodes_.end() || !it->second.key || !it->second.token) return 0;
  const Key& k = keys_[it->second.key];
  return k.in_cache && k.cache.token == it->second.token ? it->second.key : 0;
}

std::array<double, 2> ImageCache::node_decode_facts(int node_id, void* image, double version) {
  const int id = node_entry(node_id);
  if (!id) return {0, 0};
  auto& entry = keys_[id].cache;
  if (entry.version != version) return {-1, 0};
  entry.touch = ++touch_serial_;
  cache_order_.splice(cache_order_.end(), cache_order_, entry.order);
  return entry.image == image && entry.scale_present ? std::array<double, 2>{1, entry.scale} : std::array<double, 2>{0, 0};
}

const std::string& ImageCache::node_key(int node_id) const {
  static const std::string none;
  const auto it = nodes_.find(node_id);
  return it == nodes_.end() || !it->second.key ? none : keys_[it->second.key].text;
}

void ImageCache::add_entry_bytes(int id, double delta) {
  if (!id || !keys_[id].in_cache) return;
  keys_[id].cache.bytes += delta;
  bytes_ = delta < 0 ? std::max(0.0, bytes_ + delta) : bytes_ + delta;
}

void ImageCache::release_entry_pixels(int id) {
  if (!id) return;
  auto& entry = keys_[id].cache;
  add_entry_bytes(id, -entry.retained_bytes);
  entry.retained = false;
  entry.retained_bytes = 0;
}

std::vector<int> ImageCache::take_detached() {
  std::vector<int> out;
  out.swap(detached_);
  return out;
}

bool ImageCache::over() const {
  return count() > kMaxEntries || bytes_ > pixel_budget_;
}

bool ImageCache::reached_holder(int id, bool with_image, uint32_t token) {
  const std::vector<int> holders = keys_[id].holders;
  for (const int node_id : holders) {
    Node& node = nodes_[node_id];
    if (with_image && !in_kick_ && !(node.has_image && node.key == id && node.token == token) &&
        node.request != id)
      continue;
    if (reached(node)) return true;
  }
  return false;
}

// distance from the last composited node: what the paint reached most
// recently is nearest, a detached holder is far, a key nobody holds farthest
double ImageCache::distance(int id) const {
  const auto& holders = keys_[id].holders;
  double best = 4e9;
  for (const int node_id : holders) {
    const Node& node = nodes_.at(node_id);
    const double d = node.has_step
                         ? static_cast<double>(paint_step_ - node.step) + (node.detached ? 1e9 : 0)
                         : (node.detached ? 3e9 : 2e9) + node_id;
    if (d < best) best = d;
    if (best == 0) break;
  }
  return best;
}

// the paint-side half of on screen: what the last full paint and its partial
// paints still show, ignoring recorded pictures that merely hold an image
bool ImageCache::shown_by_paint(int id) {
  const Entry& e = keys_[id].cache;
  if (reached_holder(id, true, e.token)) return true;
  for (const int slot : keys_[id].leaves) {
    const Leaf& leaf = leaves_.at(slot);
    const auto full = full_serial_.find(leaf.owner);
    if (leaf.owner && (full == full_serial_.end() || leaf.serial >= full->second)) return true;
  }
  if (!e.stamped) return false;
  if (in_paint_ && e.paint_owner == paint_owner_ && e.paint_serial == paint_serial_) return true;
  const auto full = full_serial_.find(e.paint_owner);
  if (full != full_serial_.end() && e.paint_serial < full->second) return false;
  const auto drawn = nodes_.find(e.drawn_by);
  return drawn != nodes_.end() && drawn->second.key == id && !drawn->second.detached;
}

bool ImageCache::on_screen(int id) {
  return keys_[id].picture_refs > 0 || shown_by_paint(id);
}

double ImageCache::on_screen_bytes() {
  double total = 0;
  for (const int id : std::vector<int>(cache_order_.begin(), cache_order_.end()))
    if (on_screen(id)) total += keys_[id].cache.bytes;
  return total;
}

std::vector<int> ImageCache::ranked(bool with_pending, bool shown_only) {
  struct Candidate {
    int id;
    int kind;
    double distance;
    uint64_t touch;
    size_t order;
  };
  static_assert(std::is_trivially_copyable_v<Candidate>);
  std::vector<Candidate> candidates;
  if (with_pending)
    for (const int id : std::vector<int>(pending_order_.begin(), pending_order_.end()))
      if (id != job_protected_ && !job_visible_.count(id))
        candidates.push_back(
            {id, kOpDropPending, distance(id), keys_[id].pending.touch, candidates.size()});
  for (const int id : std::vector<int>(cache_order_.begin(), cache_order_.end())) {
    if (id == job_protected_ || job_visible_.count(id) ||
        (shown_only ? shown_by_paint(id) : on_screen(id))) continue;
    candidates.push_back(
        {id, kOpDropCache, distance(id), keys_[id].cache.touch, candidates.size()});
  }
  if (candidates.size() > 1) {
    std::qsort(candidates.data(), candidates.size(), sizeof(Candidate),
               [](const void* a, const void* b) {
                 const auto& l = *static_cast<const Candidate*>(a);
                 const auto& r = *static_cast<const Candidate*>(b);
                 if (l.distance != r.distance) return l.distance > r.distance ? -1 : 1;
                 if (l.touch != r.touch) return l.touch < r.touch ? -1 : 1;
                 return l.order < r.order ? -1 : (l.order > r.order ? 1 : 0);
               });
  }
  std::vector<int> ids;
  job_kinds_.clear();
  for (const auto& c : candidates) {
    ids.push_back(c.id);
    job_kinds_.push_back(c.kind);
  }
  return ids;
}

int ImageCache::emit(int op, int id) {
  job_key_ = keys_[id].text;
  const bool done = op == kOpDemote      ? demote_id(id)
                    : op == kOpDropCache ? drop_cache_id(id)
                                         : drop_pending_id(id);
  return done ? op : kOpNone;
}

void ImageCache::job_evict(const std::string& protected_key) {
  job_ = Job::kEvict;
  job_phase_ = 0;
  job_protected_ = find(protected_key);
}

void ImageCache::job_trim(double fraction) {
  job_ = Job::kTrim;
  job_phase_ = 0;
  job_target_ = static_cast<size_t>(std::max(0.0, std::floor(count() * fraction)));
  job_list_.assign(pending_order_.begin(), pending_order_.end());
  job_at_ = 0;
}

bool ImageCache::protected_from_eviction(int id, const std::function<bool(int)>& visible) {
  if (id == job_protected_ || job_visible_.contains(id)) return true;
  for (const int node_id : keys_[id].holders) {
    auto& node = nodes_.at(node_id);
    const bool held = node.has_image && node.key == id;
    const bool queued = node.queued && node.request == id;
    if (node.detached || (!held && !queued)) continue;
    if (reached(node) || visible(node_id)) {
      job_visible_.insert(id);
      return true;
    }
  }
  return false;
}

// first demote off-screen device entries whose decoded pixels stay parked,
// then drop parked pixels and off-screen entries farthest from the last
// composited node first and oldest next, and last demote or drop entries only
// live pictures hold, which releases their pictures
int ImageCache::evict_step(const std::function<bool(int)>& visible) {
  switch (job_phase_) {
    case 0:
      if (!over()) return kOpNone;
      job_visible_.clear();
      job_list_.assign(cache_order_.begin(), cache_order_.end());
      job_at_ = 0;
      job_phase_ = 1;
      [[fallthrough]];
    case 1:
      while (job_at_ < job_list_.size() && over()) {
        const int id = job_list_[job_at_++];
        if (!keys_[id].in_cache || !keys_[id].cache.retained || on_screen(id) ||
            protected_from_eviction(id, visible)) continue;
        return emit(kOpDemote, id);
      }
      if (!over()) {
        bytes_ = std::max(0.0, bytes_);
        return kOpNone;
      }
      job_list_ = ranked(true, false);
      job_at_ = 0;
      job_phase_ = 2;
      [[fallthrough]];
    case 2:
      while (job_at_ < job_list_.size() && over()) {
        const size_t at = job_at_++;
        const int id = job_list_[at];
        if (protected_from_eviction(id, visible)) continue;
        if (const int op = emit(job_kinds_[at], id)) return op;
      }
      if (!over()) {
        bytes_ = std::max(0.0, bytes_);
        return kOpNone;
      }
      job_list_ = ranked(false, true);
      job_at_ = 0;
      job_phase_ = 3;
      [[fallthrough]];
    case 3:
      while (job_at_ < job_list_.size() && over()) {
        const int id = job_list_[job_at_++];
        if (!keys_[id].in_cache || protected_from_eviction(id, visible)) continue;
        if (keys_[id].cache.retained && count() <= kMaxEntries) {
          job_phase_ = 4;
          job_at_--;
          return emit(kOpDemote, id);
        }
        return emit(kOpDropCache, id);
      }
      bytes_ = std::max(0.0, bytes_);
      return kOpNone;
    case 4: {
      const int id = job_list_[job_at_++];
      job_phase_ = 3;
      if (bytes_ > pixel_budget_ && keys_[id].in_pending) return emit(kOpDropPending, id);
      return evict_step(visible);
    }
  }
  return kOpNone;
}

int ImageCache::job_next(const std::function<bool(int)>& visible) {
  int op = kOpNone;
  switch (job_) {
    case Job::kNone:
      return kOpNone;
    case Job::kEvict:
      op = evict_step(visible);
      break;
    case Job::kTrim:
      while (!op && job_phase_ == 0 && job_at_ < job_list_.size() &&
             static_cast<size_t>(count()) > job_target_)
        op = emit(kOpDropPending, job_list_[job_at_++]);
      if (op) break;
      if (job_phase_ == 0) {
        job_phase_ = 1;
        job_list_.assign(cache_order_.begin(), cache_order_.end());
        job_at_ = 0;
      }
      while (!op && job_at_ < job_list_.size() && static_cast<size_t>(count()) > job_target_) {
        const int id = job_list_[job_at_++];
        if (keys_[id].in_cache && !on_screen(id)) op = emit(kOpDropCache, id);
      }
      break;
  }
  if (op == kOpNone) job_ = Job::kNone;
  return op;
}

bool ImageCache::key_active(std::string_view key) const {
  const int id = find(key);
  if (!id) return false;
  for (const int node_id : keys_[id].holders) {
    const Node& node = nodes_.at(node_id);
    if (node.has_image && !node.detached) return true;
  }
  return false;
}

bool ImageCache::contains(std::string_view key) const {
  const int id = find(key);
  return id && (keys_[id].in_cache || keys_[id].in_pending);
}

std::vector<int> ImageCache::holders(std::string_view key) const {
  const int id = find(key);
  return id ? keys_[id].holders : std::vector<int>{};
}

std::vector<std::string> ImageCache::prefix_keys(std::string_view prefix) const {
  std::vector<std::string> out;
  const auto it = prefixes_.find(prefix);
  if (it != prefixes_.end())
    for (const int id : it->second) out.push_back(keys_[id].text);
  return out;
}

// keys equal to a source or extending it past a '#' or a headers '\0'
std::vector<std::string> ImageCache::source_keys(std::string_view uri, bool pending) const {
  std::vector<std::string> out;
  for (const auto* map : {&prefixes_, &header_sources_}) {
    const auto it = map->find(uri);
    if (it == map->end()) continue;
    for (const int id : it->second) {
      const Key& k = keys_[id];
      const std::string& text = k.text;
      if ((pending ? k.in_pending : k.in_cache) &&
          (text.size() == uri.size() || text[uri.size()] == '#' || text[uri.size()] == '\0'))
        out.push_back(text);
    }
  }
  return out;
}

std::string ImageCache::same_uri_bucket(std::string_view uri, std::string_view exact,
                                        bool has_scale, double scale) const {
  const auto it = prefixes_.find(uri);
  if (it == prefixes_.end()) return {};
  int best = 0;
  double best_pixels = -1;
  for (const int id : it->second) {
    const Key& k = keys_[id];
    if (k.text == exact || !k.in_cache || k.cache.has_scale != has_scale ||
        (has_scale && k.cache.scale != scale))
      continue;
    if (k.cache.pixels > best_pixels) {
      best_pixels = k.cache.pixels;
      best = id;
    }
  }
  return best ? keys_[best].text : std::string{};
}

}  // namespace peach_image
