#pragma once

#include "image_request.h"

#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// the image loader's cache policy: decoded entries on the device (cache) and
// parked decoded pixels (pending), their byte budget, which nodes hold or
// request each key, what the paints still show, and the order eviction drops
// entries in. the loader keeps only the image and pixel objects; every
// bookkeeping decision is made here.
namespace peach_image {

enum Op : int { kOpNone = 0, kOpDemote = 1, kOpDropCache = 2, kOpDropPending = 3 };
enum LoadFlag : int {
  kLoadStarted = 1, kLoadEnded = 2, kLoadRequested = 4, kLoadFailed = 8, kLoadLive = 16,
};

struct CacheRow {
  int source = -1;
  bool pending = false;
  std::optional<DecodeRequest> request;
};

struct CacheRows {
  int total = 0;
  std::vector<CacheRow> rows;
};

struct ImageLoadState {
  std::optional<std::string> source_key, file_source_key, uri, request_key, failed_key;
  std::optional<double> token;
  bool started = false, ended = false;
};
struct ImageRequestToken { double token; bool changed; bool tracked; };
enum AcquireFlag {
  kAcquireOffscreen = 1, kAcquireKeep = 2, kAcquireClear = 4,
  kAcquireClearUri = 8, kAcquireWait = 16, kAcquireChanged = 32, kAcquireTracked = 64
};
struct ImageAcquireInput {
  double width, height, request_scale;
  std::optional<double> native_scale;
  std::string resize_mode;
  bool source_rect, detached, recording, prewarm, context, parent;
  int owner;
};
struct ImageAcquisition {
  DecodeRequest request;
  std::string source;
  double token = 0;
  int flags = 0;
};
struct ImageLoadCheckpoint {
  double serial = 0;
  std::vector<std::pair<int, ImageLoadState>> loads;
  std::vector<std::string> painted;
  std::vector<int> failed;
  uint64_t queue_serial = 0, deferred_serial = 0;
  std::vector<std::pair<uint64_t, int>> queued, deferred;
};

struct HeldImage {
  void* image = nullptr;
  int version = 0;
  bool mipmapped = false;
};

struct DeviceFrameSlot {
  std::shared_ptr<const HeldImage> held;
  uint64_t revision = 0;
  // a reader drew the held image since it was bound
  mutable bool drawn = false;
};

struct StaticImageRequest {
  void* image = nullptr;
  double token = 0;
  int entry = 0;
  bool mipmapped = false;
};
StaticImageRequest held_static_image_request(int node);
bool resolve_ready_device_frame(int node, int slot, std::string& out_uri,
                                std::shared_ptr<const DeviceFrameSlot>& out_slot);
void* bind_imported_live_frame(int cacheId, std::string_view uri);
uint64_t live_frame_revision(const std::string& key);

class ImageCache {
 public:
  // small previews and multi-tile boards can reach a low entry limit well before the byte budget.
  static constexpr int kMaxEntries = 4096;
  static constexpr double kPixelBudget = 192.0 * 1024 * 1024;
  static constexpr double kConstrainedPixelBudget = 16.0 * 1024 * 1024;

  double pixel_budget() const { return pixel_budget_; }
  void set_pixel_budget(double bytes) { pixel_budget_ = bytes > 0 ? bytes : kPixelBudget; }

  // a node's view of the cache, by node id
  int node_hold(int node, const std::string& key, bool cached, bool has_image);
  const ImageLoadState& load_state(int node) const;
  const HeldImage* held_image(int node) const;
  void set_held_image(int node, std::shared_ptr<const HeldImage>);
  uint64_t held_image_epoch() const { return held_image_epoch_; }
  std::vector<int> held_image_nodes() const;
  uint32_t active_load(int node) const;
  void set_active_load(int node, uint32_t load);
  ImageLoadCheckpoint load_checkpoint() const;
  void load_restore(const ImageLoadCheckpoint& checkpoint);
  bool load_source_current(int node, const std::string& source) const;
  void load_source(int node, std::string uri, std::string source, std::optional<std::string> file);
  void load_clear_source(int node);
  bool load_invalidate(int node);
  ImageRequestToken load_ensure(int node, const std::string& key);
  ImageAcquisition load_acquire(int node, const ImageAcquireInput& input);
  bool load_current(int node, double token, const std::string& key, const std::string& uri) const;
  bool load_event_current(int node, const std::string& uri, const std::optional<std::string>& source) const;
  std::pair<bool, std::optional<std::string>> load_start(int node);
  std::pair<bool, std::optional<std::string>> load_end(int node);
  bool load_retry_file(int node);
  void load_fail(int node, std::string key);
  void load_unfail(int node);
  std::vector<int> failed_nodes() const;
  size_t failed_uri_count() const;
  void load_clear_file(int node);
  int load_flags(int node) const;
  std::optional<double> load_held_token(int node) const;
  bool was_painted(const std::string& source) const { return painted_.count(source) != 0; }
  void node_set_detached(int node, bool detached);
  bool node_detached(int node) const;
  void node_mark(int node, int owner);
  void node_clear(int node);
  bool node_reached(int node);
  bool node_reached_flag(int node) const;
  bool node_queue(int node);
  bool node_set_queued(int node, bool queued);
  uint64_t queue_serial() const { return queue_serial_; }
  int* queued_count_address() { return &queued_count_; }
  const auto& queued_nodes() const { return queued_; }
  std::optional<std::pair<uint64_t, int>> queued_next(uint64_t after) const;
  void node_defer(int node);
  bool node_deferred(int node) const;
  std::vector<int> take_deferred();
  void node_release(int node);
  int node_draw(int node, bool recording, bool touch);

  void paint_begin(int owner, bool full);
  void paint_resume(bool full);
  bool paint_end();
  void set_kick(bool kick) { in_kick_ = kick; }
  bool in_paint() const { return in_paint_; }
  int paint_owner() const { return paint_owner_; }
  double paint_serial() const { return static_cast<double>(paint_serial_); }
  double full_paints() const { return static_cast<double>(full_paints_); }
  double partial_paints() const { return static_cast<double>(partial_paints_); }

  bool recording_picture() const { return !picture_recordings_.empty(); }
  void picture_use(const std::string& key);
  void picture_begin();
  void picture_end(int host);
  void picture_replay(int host);
  void picture_release(int host);
  std::vector<int> offscreen_pictures() const;
  // a leaf's own picture (a Canvas) draws images no node holds. each new picture
  // begins, names its images, and is stamped by every paint that reaches the leaf
  void leaf_begin(int slot);
  void leaf_use(int slot, const std::string& key);
  void leaf_draw(int slot);
  void leaf_release(int slot);

  // stores. nodes an op detaches from their image are read with take_detached
  // `image` is the entry's decoded image, which the cache holds a reference to
  // through retain_image until the entry leaves the cache
  void cache_insert(const std::string& key, double bytes, double pixels, bool has_scale,
                    double scale, bool retained, double retained_bytes, void* image,
                    double version, bool scale_present, double intrinsic_width);
  // the key id of `key`'s cached entry, else 0; that entry's image; a key id's key
  int cached_entry(std::string_view key) const;
  void mark_prewarmed(std::string_view key) {
    if (const int id = cached_entry(key)) keys_[id].cache.prewarmed = true;
  }
  bool is_prewarmed(std::string_view key) const {
    const int id = cached_entry(key);
    return id && keys_[id].cache.prewarmed;
  }
  int entry_paint_owner(std::string_view key) const {
    const int id = cached_entry(key);
    return id ? keys_[id].cache.paint_owner : 0;
  }
  void* entry_image(int id) const { return keys_[id].cache.image; }
  double entry_intrinsic_width(int id) const { return keys_[id].cache.intrinsic_width; }
  const std::string& key_text(int id) const { return keys_[id].text; }
  void (*retain_image)(void*) = nullptr;
  void (*release_image)(const std::string& key, void* image) = nullptr;
  void pending_insert(const std::string& key, double bytes, bool has_scale, double scale,
                      bool demote_cached);
  bool demote(std::string_view key);
  bool drop_cache(std::string_view key);
  bool drop_pending(std::string_view key);
  void touch_cache(std::string_view key);
  void touch_pending(std::string_view key);
  // the key id whose current cache entry `node_id` draws, else 0
  int node_entry(int node_id) const;
  std::array<double, 2> node_decode_facts(int node_id, void* image, double version);
  // the key the node holds its image under, empty for none
  const std::string& node_key(int node_id) const;
  void add_entry_bytes(int id, double delta);
  void release_entry_pixels(int id);
  // called with a key id as its cache entry retires
  void set_retire_listener(void (*listener)(int id)) { retire_listener_ = listener; }
  std::vector<int> take_detached();

  // eviction runs as a job, one op per step, so the side effects of a step
  // (boundary invalidations releasing pictures) reach the next decision
  bool needs_evict() const { return over(); }
  void job_evict(const std::string& protected_key);
  void job_trim(double fraction);
  int job_next(const std::function<bool(int)>& visible);
  const std::string& job_key() const { return job_key_; }

  bool key_active(std::string_view key) const;
  bool contains(std::string_view key) const;
  std::vector<int> holders(std::string_view key) const;
  std::vector<std::string> prefix_keys(std::string_view prefix) const;
  std::vector<std::string> source_keys(std::string_view uri, bool pending) const;
  std::string same_uri_bucket(std::string_view uri, std::string_view exact, bool has_scale,
                              double scale) const;
  double bytes() const { return bytes_; }
  int count() const { return static_cast<int>(cache_order_.size() + pending_order_.size()); }
  double on_screen_bytes();
  CacheRows rows() const;

 private:
  struct Picture {
    std::unordered_set<int> keys;
    int owner = 0;
    uint64_t serial = 0;
  };
  std::vector<std::unordered_set<int>> picture_recordings_;
  std::unordered_map<int, Picture> pictures_;
  // a Canvas cycling its frames' images names each again within this many pictures
  static constexpr uint64_t kLeafPictures = 120;
  struct Leaf {
    // key id -> the last picture that named it
    std::unordered_map<int, uint64_t> keys;
    uint64_t picture = 0;
    int owner = 0;
    uint64_t serial = 0;
  };
  std::unordered_map<int, Leaf> leaves_;
  struct Entry {
    void* image = nullptr;
    double bytes = 0;
    double retained_bytes = 0;
    bool retained = false;
    double pixels = 0;
    double intrinsic_width = 0;
    bool has_scale = false;
    bool prewarmed = false;
    double scale = 0;
    double version = 0;
    bool scale_present = false;
    uint64_t touch = 0;
    uint32_t token = 0;
    int paint_owner = 0;
    uint64_t paint_serial = 0;
    bool stamped = false;
    int drawn_by = 0;
    std::list<int>::iterator order;
  };
  struct Key {
    std::string text;
    bool in_cache = false;
    bool in_pending = false;
    bool indexed = false;
    Entry cache;
    Entry pending;
    std::vector<int> holders;
    std::vector<int> leaves;
    int picture_refs = 0;
  };
  struct Node {
    ImageLoadState load;
    std::shared_ptr<const HeldImage> heldImage;
    std::optional<std::string> held_uri;
    int key = 0;
    int request = 0;
    uint32_t token = 0, activeLoad = 0;
    bool has_image = false;
    bool reached = false;
    bool detached = false;
    bool queued = false;
    bool failed = false;
    std::list<int>::iterator failure;
    uint64_t queue_token = 0, deferred_token = 0;
    int owner = 0;
    bool has_serial = false;
    uint64_t serial = 0;
    bool has_step = false;
    uint64_t step = 0;
    uint64_t painted_generation = 0;
  };
  enum class Job { kNone, kEvict, kTrim };

  int intern(const std::string& key);
  int find(std::string_view key) const;
  void maybe_free(int id);
  void index(int id, bool add);
  void track(int node_id, Node& node, int key, int request);
  void mark(Node& node, int owner);
  void clear_failure(Node& node);
  void unhold(int id, int node_id);
  void unhold_leaf(int id, int slot);
  bool over() const;
  bool reached(Node& node);
  bool reached_holder(int id, bool with_image, uint32_t token);
  double distance(int id) const;
  bool shown_by_paint(int id);
  bool on_screen(int id);
  void detach(int id, uint32_t token);
  void remove_cache(int id);
  void remove_pending(int id);
  bool demote_id(int id);
  bool drop_cache_id(int id);
  bool drop_pending_id(int id);
  int emit(int op, int id);
  bool protected_from_eviction(int id, const std::function<bool(int)>& visible);
  int evict_step(const std::function<bool(int)>& visible);
  std::vector<int> ranked(bool pending, bool shown_only);

  struct StringViewHash {
    using is_transparent = void;
    size_t operator()(std::string_view value) const noexcept {
      return std::hash<std::string_view>{}(value);
    }
    size_t operator()(const std::string& value) const noexcept {
      return std::hash<std::string_view>{}(value);
    }
  };
  struct StringViewEqual {
    using is_transparent = void;
    bool operator()(std::string_view a, std::string_view b) const noexcept { return a == b; }
  };

  std::vector<Key> keys_{1};
  std::vector<int> free_keys_;
  std::unordered_map<std::string, int, StringViewHash, StringViewEqual> ids_;
  std::unordered_map<std::string, std::vector<int>, StringViewHash, StringViewEqual> prefixes_;
  // keys carrying request headers ('\0'-joined) by their source
  std::unordered_map<std::string, std::vector<int>, StringViewHash, StringViewEqual>
      header_sources_;
  std::unordered_map<int, Node> nodes_;
  void (*retire_listener_)(int id) = nullptr;
  std::unordered_set<std::string, StringViewHash, StringViewEqual> painted_;
  std::deque<std::string> painted_order_;
  uint64_t painted_generation_ = 1;
  uint64_t held_image_epoch_ = 1;
  std::list<int> cache_order_;
  std::list<int> pending_order_;
  std::unordered_map<int, uint64_t> full_serial_;
  std::vector<int> detached_;
  double bytes_ = 0;
  double pixel_budget_ = kPixelBudget;
  uint64_t touch_serial_ = 0;
  uint32_t token_serial_ = 0;
  double load_token_serial_ = 0;
  uint64_t paint_serial_ = 0;
  int paint_owner_ = 0;
  bool paint_full_ = false;
  bool in_paint_ = false;
  bool in_kick_ = false;
  uint64_t paint_step_ = 0;
  uint64_t full_paints_ = 0;
  uint64_t partial_paints_ = 0;

  int queued_count_ = 0;
  std::list<int> failed_nodes_;
  uint64_t queue_serial_ = 0, deferred_serial_ = 0;
  std::map<uint64_t, int> queued_, deferred_;
  Job job_ = Job::kNone;
  int job_phase_ = 0;
  int job_protected_ = 0;
  size_t job_target_ = 0;
  size_t job_at_ = 0;
  std::vector<int> job_list_;
  std::vector<int> job_kinds_;
  std::unordered_set<int> job_visible_;
  std::string job_key_;
};

ImageCache& image_cache();
#ifdef PEACH_GUEST
bool installGuestMarkerImage(const std::string& source, const uint8_t* bytes, size_t length);
#endif
void settle_paint_entry(int id);

}  // namespace peach_image
