#pragma once

#include "bridge_records.h"
#include "op_code.h"
#include "peach_core_accessibility.h"
#include "peach_core_css.h"
#include "dom/route.h"
#include "peach_core_focus.h"
#include "peach_core_vector.h"
#include "polyline_record.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace peach {

namespace commit {

struct FixedResult {
  uint32_t* out;
  size_t capacity;

  uint32_t* operator()(size_t words) const { return words <= capacity ? out : nullptr; }
};
constexpr size_t stride = 12;
// web/commit.ts names each op; append new ops at the end
#define PEACH_COMMIT_OPS(X) \
  X(create) \
  X(insert) \
  X(release) \
  X(style) \
  X(text) \
  X(image) \
  X(scroll) \
  X(observe) \
  X(addRecognizer) \
  X(setRecognizer) \
  X(removeRecognizer) \
  X(resource) \
  X(releaseResource) \
  X(root) \
  X(paragraph) \
  X(list) \
  X(listBind) \
  X(polyline) \
  X(accessibility) \
  X(vector) \
  X(cssElement) \
  X(createCssNode) \
  X(cssSheet) \
  X(clearResponders) \
  X(nativeContainer) \
  X(focus) \
  X(instantiateTemplate) \
  X(interaction) \
  X(domListen) \
  X(remove) \
  X(activityVisibility) \
  X(seen)

enum Op : uint32_t {
#define PEACH_COMMIT_OP(name) name = peach_op_code(#name),
  PEACH_COMMIT_OPS(PEACH_COMMIT_OP)
#undef PEACH_COMMIT_OP
};

constexpr bool known(uint32_t op) {
  switch (op) {
#define PEACH_COMMIT_OP(name) case name:
    PEACH_COMMIT_OPS(PEACH_COMMIT_OP)
#undef PEACH_COMMIT_OP
    return true;
  }
  return false;
}

struct StaticTemplate {
  struct Node {
    uint32_t parent, css, cssLength, textLength;
  };
  std::vector<Node> nodes;
  std::vector<uint8_t> bytes;
};

template<class Template>
inline bool readTemplate(const uint8_t* bytes, size_t length, uint32_t count,
    Template& out) {
  if (!count || count > length / 16) return false;
  const BridgeRecord record(bytes, length);
  size_t at = 0;
  out.nodes.reserve(count);
  for (uint32_t index = 0; index < count; ++index) {
    if (!record.contains(at, 3, sizeof(uint32_t))) return false;
    const auto parent = record.read<uint32_t>(at);
    const auto cssLength = record.read<uint32_t>(at + 4);
    const auto textLength = record.read<uint32_t>(at + 8);
    at += 12;
    if ((index ? !parent || parent > index : parent != 0) ||
        cssLength < 4 || cssLength > length - at)
      return false;
    if (textLength != UINT32_MAX && textLength > length - at - cssLength)
      return false;
    out.nodes.push_back({parent, uint32_t(at), cssLength, textLength});
    at += cssLength;
    if (textLength != UINT32_MAX) at += textLength;
  }
  if (at != length) return false;
  out.bytes.assign(bytes, bytes + length);
  return true;
}

struct DefaultHost {
  static constexpr bool kHasCss = false;
  using Template = StaticTemplate;
  struct Scope {
    explicit operator bool() const { return true; }
  };
  static Scope enterSurface(peach_core*, peach_surface) { return {}; }
  static void deferLayout(peach_txn*) {}
  static bool commitDetached(peach_txn*) { return false; }
  static peach_status retainDetached(peach_txn*, peach_node) { return PEACH_E_STATE; }
  static peach_status stageRetirement(peach_txn* txn, peach_node root) {
    return peach_txn_remove(txn, root);
  }
  static const Template* templateById(peach_core*, uint32_t) { return nullptr; }
  static void mergeTemplates(peach_core*, std::unordered_map<uint32_t, Template>&) {}
  static peach_status stageCssElement(peach_txn*, peach_node, const uint8_t*, size_t, uint32_t, uint32_t) {
    return PEACH_E_STATE;
  }
};
}  // namespace commit

struct NativeContainerCommand {
  peach_node node;
  std::vector<uint8_t> payload;
  size_t kindLength;
};

struct ScrollCommitObserver {
  void* context;
  void (*set)(void*, peach_node, const peach_scroll_props&);
  void (*release)(void*, peach_node);
};

// decodes one commit's rows into a transaction. a commit that streams in hands
// its rows to stage() as they are written and the rest to finish(), which runs
// the same handlers, so a streamed commit stages exactly what one call would.
template<class Host = commit::DefaultHost>
class BridgeCommit {
 public:
  BridgeCommit(peach_core* core, peach_surface surface, bool insertBefore,
               std::vector<NativeContainerCommand>* containers = nullptr, bool sharedCssText = false,
               const ScrollCommitObserver* scrollObserver = nullptr)
      : core_(core), surface_(surface), insertBefore_(insertBefore), containers_(containers),
        sharedCssText_(sharedCssText), scrollObserver_(scrollObserver) {}
  BridgeCommit(const BridgeCommit&) = delete;
  BridgeCommit& operator=(const BridgeCommit&) = delete;

  // a row stage() takes names only nodes and resources created by earlier
  // rows and reaches nothing outside the transaction and resource store
  static constexpr bool streamable(uint32_t op) {
    using namespace commit;
    switch (op) {
      case create: case createCssNode: case instantiateTemplate: case resource: case insert:
      case style: case text: case image: case observe: case accessibility: case vector:
      case cssElement: case cssSheet: case interaction: case paragraph: case polyline: case seen:
        return true;
      default:
        return false;
    }
  }

  size_t rows() const { return staged_; }
  bool staging() const { return txn_ != nullptr; }

  // decodes rows in order until one is not streamable; returns how many it took
  size_t stage(const uint32_t* words, size_t count, const uint8_t* bytes, size_t byteLength) {
    using namespace commit;
    const auto scope = Host::enterSurface(core_, surface_);
    if (!scope || status_ != PEACH_OK) return 0;
    size_t taken = 0, creates = 0;
    for (; taken < count; ++taken) {
      const uint32_t* row = words + taken * stride;
      if (!streamable(row[0])) break;
      creates += row[0] == create || row[0] == createCssNode;
    }
    if (!taken) return 0;
    if (!txn_ && !begin()) return 0;
    if (creates) status_ = peach_txn_reserve(txn_, creates);
    for (size_t index = 0; index < taken && status_ == PEACH_OK; ++index) {
      const uint32_t* row = words + index * stride;
      if (!valid(row, byteLength)) { status_ = PEACH_E_INVALID; break; }
      createRow(row, bytes);
      if (status_ == PEACH_OK && row[0] != create && row[0] != resource) opRow(row, bytes, byteLength);
    }
    staged_ += taken;
    return status_ == PEACH_OK ? taken : 0;
  }

  // commits what stage() built as detached subtrees, so finish() mostly
  // attaches them; stops for good once a staged row reaches an older node
  void commitStaged() {
    const auto scope = Host::enterSurface(core_, surface_);
    if (!scope || !txn_) return;
    flush();
    if (status_ == PEACH_OK && detaching_) detaching_ = Host::commitDetached(txn_);
  }

  // decodes the rows stage() did not take and commits; words holds every row
  template<class AllocateResult>
  peach_status finish(const uint32_t* words, size_t length, const uint8_t* bytes, size_t byteLength,
                      AllocateResult allocateResult) {
    using namespace commit;
    const auto scope = Host::enterSurface(core_, surface_);
    if (!scope) return fail(PEACH_E_INVALID);
    if (length % stride || (length && !words) || (byteLength && !bytes) || length < staged_ * stride)
      return fail(PEACH_E_INVALID);
    const uint8_t empty = 0;
    if (!byteLength) bytes = &empty;
    const size_t from = staged_ * stride;
    bool creates = false, addsRecognizers = false;
    size_t createdNodes = 0;
    for (size_t at = from; at < length; at += stride) {
      const uint32_t* row = words + at;
      if (!valid(row, byteLength)) return fail(PEACH_E_INVALID);
      creates |= row[0] == create || row[0] == createCssNode || row[0] == instantiateTemplate || row[0] == resource;
      createdNodes += row[0] == create || row[0] == createCssNode;
      addsRecognizers |= row[0] == addRecognizer;
    }
    if (status_ == PEACH_OK && !txn_) begin();
    if (status_ == PEACH_OK && createdNodes) status_ = peach_txn_reserve(txn_, createdNodes);
    if (creates) {
      nodes_.reserve(nodes_.size() + createdNodes);
      for (size_t at = from; at < length && status_ == PEACH_OK; at += stride) createRow(words + at, bytes);
    }
    if (addsRecognizers) {
      for (size_t at = from; at < length && status_ == PEACH_OK; at += stride) {
        const uint32_t* row = words + at;
        if (row[0] != addRecognizer) continue;
        RecognizerRecord desc(bytes + row[9], row[10], relation(), false);
        peach_recognizer recognizer = 0;
        const peach_node node = resolve(row + 1, nodes_);
        if (status_ == PEACH_OK) status_ = row[3] == recognizers_.size() + 1 && !row[4]
          && desc.valid ? peach_txn_add_recognizer(txn_, node, &desc.value, &recognizer) : PEACH_E_INVALID;
        recognizers_.push_back(recognizer);
      }
    }
    for (size_t at = from; at < length && status_ == PEACH_OK; at += stride) {
      const uint32_t* row = words + at;
      if (row[0] == create || row[0] == resource) continue;
      opRow(row, bytes, byteLength);
    }
    flush();
    uint32_t* result = nullptr;
    if (status_ == PEACH_OK) {
      result = allocateResult(3 + 2 * (nodes_.size() + recognizers_.size()) + resources_.size());
      if (!result) status_ = PEACH_E_NO_MEMORY;
    }
    if (status_ == PEACH_OK) {
      Host::deferLayout(txn_);
      status_ = peach_txn_commit(txn_);
    }
    if (status_ != PEACH_OK) return fail(status_);
    txn_ = nullptr;
    if constexpr (Host::kHasCss) Host::mergeTemplates(core_, templates_);
    if (responderToClear_ && peach_core_current_responder(core_) == responderToClear_)
      peach_core_clear_responder(core_);
    for (peach_resource value : releases_) peach_resource_release(core_, value);
    *result++ = uint32_t(nodes_.size());
    *result++ = uint32_t(recognizers_.size());
    *result++ = uint32_t(resources_.size());
    const auto handles = [&](const auto& values) {
      for (uint64_t value : values) { *result++ = uint32_t(value); *result++ = uint32_t(value >> 32); }
    };
    handles(nodes_); handles(recognizers_);
    std::copy(resources_.begin(), resources_.end(), result);
    return PEACH_OK;
  }

  // drops whatever stage() staged, as a failed commit does
  void abandon() {
    const auto scope = Host::enterSurface(core_, surface_);
    fail(PEACH_E_STATE);
  }

 private:
  using Template = typename Host::Template;

  bool begin() {
    status_ = peach_txn_begin(core_, surface_, &txn_);
    return status_ == PEACH_OK;
  }
  peach_status fail(peach_status status) {
    if (txn_) peach_txn_abandon(txn_);
    txn_ = nullptr;
    for (peach_resource value : resources_) peach_resource_release(core_, value);
    resources_.clear();
    status_ = status;
    return status;
  }
  static bool valid(const uint32_t* row, size_t byteLength) {
    return commit::known(row[0]) && row[9] <= byteLength && row[10] <= byteLength - row[9] &&
           !(row[10] && row[9] % 8);
  }
  const Template* templateById(uint32_t id) {
    if (const auto found = templates_.find(id); found != templates_.end()) return &found->second;
    return Host::templateById(core_, id);
  }
  template<class Created>
  uint64_t resolve(const uint32_t* pair, const Created& created) {
    if (pair[1]) return uint64_t(pair[0]) | uint64_t(pair[1]) << 32;
    if (!pair[0]) return 0;
    if (pair[0] > created.size()) { status_ = PEACH_E_STALE_HANDLE; return 0; }
    return created[pair[0] - 1];
  }
  auto relation() {
    return [this](peach_recognizer value) -> peach_recognizer {
      if (value >> 32 || !value) return value;
      if (value > recognizers_.size()) { status_ = PEACH_E_STALE_HANDLE; return 0; }
      return recognizers_[value - 1];
    };
  }
  void flush() {
    if (status_ == PEACH_OK && !structure_.empty()) status_ = peach_txn_apply(txn_, structure_.data(), structure_.size());
    structure_.clear();
  }

  void createRow(const uint32_t* row, const uint8_t* bytes) {
    using namespace commit;
    if (row[0] == create) {
      peach_node node = 0;
      status_ = row[1] == nodes_.size() + 1 && !row[2] && row[3] <= 1 && !row[4] && row[11] <= PEACH_NODE_VECTOR
        ? peach_txn_create(txn_, static_cast<peach_node_kind>(row[11]), &node) : PEACH_E_INVALID;
      if (status_ == PEACH_OK && row[3]) status_ = Host::retainDetached(txn_, node);
      nodes_.push_back(node);
    } else if (row[0] == createCssNode) {
      if constexpr (!Host::kHasCss) {
        status_ = PEACH_E_STATE;
      } else {
        peach_node node = 0;
        if (row[1] != nodes_.size() + 1 || row[2] || !row[3] || row[4] || row[6] ||
            (row[11] != PEACH_NODE_BOX && row[11] != PEACH_NODE_TEXT))
          status_ = PEACH_E_INVALID;
        else status_ = peach_txn_create(txn_, static_cast<peach_node_kind>(row[11]), &node);
        nodes_.push_back(node);
      }
    } else if (row[0] == instantiateTemplate) {
      if constexpr (!Host::kHasCss) {
        status_ = PEACH_E_STATE;
      } else {
        const auto id = row[3];
        if (!id || row[2] || row[4] || row[1] != nodes_.size() + 1) {
          status_ = PEACH_E_INVALID;
          return;
        }
        if (row[10]) {
          const auto* encoded = bytes + row[9];
          const auto* existing = templateById(id);
          const bool valid = existing
            ? existing->bytes.size() == row[10] &&
              std::memcmp(existing->bytes.data(), encoded, row[10]) == 0
            : readTemplate(encoded, row[10], row[11], templates_[id]);
          if (!valid) {
            status_ = PEACH_E_INVALID;
            return;
          }
        }
        const auto* record = templateById(id);
        if (!record || record->nodes.size() != row[11]) {
          status_ = PEACH_E_INVALID;
          return;
        }
        for (const auto& spec : record->nodes) {
          peach_node node = 0;
          status_ = peach_txn_create(txn_, spec.textLength == UINT32_MAX ? PEACH_NODE_BOX : PEACH_NODE_TEXT, &node);
          if (status_ != PEACH_OK) return;
          nodes_.push_back(node);
        }
      }
    } else if (row[0] == resource) {
      const auto* url = reinterpret_cast<const char*>(bytes + row[9]);
      peach_resource value = 0;
      status_ = row[11] == resources_.size() + 1
        ? peach_resource_create(core_, url, row[10], &value) : PEACH_E_INVALID;
      resources_.push_back(value);
    }
  }

  void opRow(const uint32_t* row, const uint8_t* bytes, size_t byteLength) {
    using namespace commit;
    const uint32_t op = row[0];
    if (op == createCssNode) {
      if constexpr (Host::kHasCss) {
        const auto textAt = row[7];
        const auto textCount = row[8];
        const auto cssBytes = row[10];
        if (!cssBytes || bool(textCount) != (row[11] == PEACH_NODE_TEXT) ||
            (textCount && (textAt > byteLength || textCount - 1 > byteLength - textAt))) {
          status_ = PEACH_E_INVALID;
          return;
        }
        const auto node = resolve(row + 1, nodes_);
        const auto parent = resolve(row + 3, nodes_);
        const auto previous = resolve(row + 5, nodes_);
        if (status_ == PEACH_OK)
          status_ = sharedCssText_
              ? Host::stageCssElement(txn_, node, bytes, byteLength, row[9], cssBytes)
              : peach_txn_css_element(txn_, node, bytes + row[9], cssBytes);
        if (status_ == PEACH_OK && textCount)
          status_ = peach_txn_set_text(txn_, node, reinterpret_cast<const char*>(bytes + textAt), textCount - 1);
        if (status_ == PEACH_OK)
          structure_.push_back({PEACH_COMMAND_INSERT_AFTER, 0, node, parent, previous});
      }
      return;
    }
    if (op == remove) {
      flush();
      const peach_node node = resolve(row + 1, nodes_);
      if (status_ == PEACH_OK) {
        if (row[3] > 1 || row[4]) status_ = PEACH_E_INVALID;
        else if (row[3]) {
          status_ = Host::stageRetirement(txn_, node);
          // the branch leaves the screen now, though its nodes are released in later commits
          if (status_ == PEACH_OK && scrollObserver_) scrollObserver_->release(scrollObserver_->context, node);
        } else status_ = peach_txn_remove(txn_, node);
      }
      return;
    }
    if (op == insert || op == release) {
      const peach_node node = resolve(row + 1, nodes_);
      const peach_node parent = op == insert ? resolve(row + 3, nodes_) : 0;
      if (op == insert && insertBefore_) {
        flush();
        const peach_node before = resolve(row + 7, nodes_);
        if (status_ == PEACH_OK) status_ = peach_txn_insert(txn_, parent, node, before);
        return;
      }
      const peach_node sibling = op == insert ? resolve(row + 5, nodes_) : 0;
      const uint32_t command = op == insert ? PEACH_COMMAND_INSERT_AFTER : PEACH_COMMAND_RELEASE;
      structure_.push_back({command, 0, node, parent, sibling});
      if (op == release && scrollObserver_) scrollObserver_->release(scrollObserver_->context, node);
      return;
    }
    flush();
    if (status_ != PEACH_OK) return;
    if (op == setRecognizer || op == addRecognizer || op == removeRecognizer) {
      const peach_recognizer recognizer = resolve(row + (op == addRecognizer ? 3 : 1), recognizers_);
      if (op == removeRecognizer) {
        if (status_ == PEACH_OK) status_ = peach_txn_remove_recognizer(txn_, recognizer);
      } else {
        RecognizerRecord desc(bytes + row[9], row[10], relation());
        if (status_ == PEACH_OK) status_ = desc.valid ? peach_txn_set_recognizer(txn_, recognizer, &desc.value) : PEACH_E_INVALID;
      }
      return;
    }
    if (op == releaseResource) {
      const peach_resource value = resolve(row + 1, resources_);
      if (status_ == PEACH_OK) releases_.push_back(value);
      return;
    }
    const peach_node node = resolve(row + 1, nodes_);
    if (status_ != PEACH_OK) return;
    switch (op) {
      case nativeContainer:
        if (!containers_ || !row[11] || row[11] >= row[10]) status_ = PEACH_E_INVALID;
        // host callbacks can run javascript before container configuration.
        else containers_->push_back({node, {bytes + row[9], bytes + row[9] + row[10]}, row[11]});
        break;
      case clearResponders: {
        if (row[10] % sizeof(peach_node)) { status_ = PEACH_E_INVALID; break; }
        const auto active = peach_core_current_responder(core_);
        if (!active) break;
        const BridgeRecord record(bytes + row[9], row[10]);
        for (size_t offset = 0; offset < row[10]; offset += sizeof(peach_node)) {
          if (record.read<peach_node>(offset) != active) continue;
          responderToClear_ = active;
          break;
        }
        break;
      }
      case vector: status_ = peach_txn_set_vector(txn_, node, bytes + row[9], row[10]); break;
      case accessibility: status_ = peach_txn_set_accessibility(txn_, node, bytes + row[9], row[10]); break;
      case interaction: status_ = peach_txn_set_interaction(txn_, node, row[11], bytes + row[9], row[10]); break;
      case seen:
        if constexpr (Host::kHasCss) Host::seen(core_);
        break;
      case activityVisibility:
        if (row[11] > 1 || !node || row[10]) status_ = PEACH_E_INVALID;
        else if constexpr (requires { Host::stageActivityVisibility(txn_, node, row[11]); })
          status_ = Host::stageActivityVisibility(txn_, node, row[11]);
        break;
      case style:
        status_ = (row[11] ? peach_txn_replace_style : peach_txn_set_style)(txn_, node, bytes + row[9], row[10]);
        break;
      case instantiateTemplate: {
        if constexpr (!Host::kHasCss) {
          status_ = PEACH_E_STATE;
        } else {
          const auto& record = *templateById(row[3]);
          const auto first = row[1] - 1;
          for (size_t index = 0; index < record.nodes.size() && status_ == PEACH_OK; ++index) {
            const auto& spec = record.nodes[index];
            const auto target = nodes_[first + index];
            const auto* css = record.bytes.data() + spec.css;
            status_ = peach_txn_css_element(txn_, target, css, spec.cssLength);
            if (status_ == PEACH_OK && spec.textLength != UINT32_MAX)
              status_ = peach_txn_set_text(txn_, target, reinterpret_cast<const char*>(css + spec.cssLength), spec.textLength);
            if (status_ == PEACH_OK && spec.parent)
              status_ = peach_txn_insert(txn_, nodes_[first + spec.parent - 1], target, 0);
          }
        }
        break;
      }
      case cssElement:
        if constexpr (!Host::kHasCss) {
          status_ = PEACH_E_STATE;
        } else {
          status_ = sharedCssText_
              ? Host::stageCssElement(txn_, node, bytes, byteLength, row[9], row[10])
              : peach_txn_css_element(txn_, node, bytes + row[9], row[10]);
        }
        break;
      case cssSheet:
        if constexpr (!Host::kHasCss) {
          status_ = PEACH_E_STATE;
        } else {
          status_ = row[11] >= PEACH_CSS_SHEET_ADD && row[11] <= PEACH_CSS_SHEET_ADD_COMPLETE
              ? peach_txn_css_sheet(txn_, static_cast<peach_css_sheet_op>(row[11]),
                  row[3], static_cast<int32_t>(row[7]), bytes + row[9], row[10])
              : PEACH_E_INVALID;
        }
        break;
      case polyline: {
        PolylineRecord props(bytes + row[9], row[10]);
        status_ = props.valid ? peach_txn_set_polyline(txn_, node, &props.value) : PEACH_E_INVALID;
        break;
      }
      case text: {
        status_ = peach_txn_set_text(txn_, node, reinterpret_cast<const char*>(bytes + row[9]), row[10]);
        break;
      }
      case image: {
        const peach_resource value = resolve(row + 3, resources_);
        if (status_ == PEACH_OK) status_ = peach_txn_set_image(txn_, node, value);
        break;
      }
      case commit::scroll: {
        ScrollRecord props(bytes + row[9], row[10]);
        status_ = props.valid ? peach_txn_set_scroll(txn_, node, &props.value) : PEACH_E_INVALID;
        if (status_ == PEACH_OK && scrollObserver_)
          scrollObserver_->set(scrollObserver_->context, node, props.value);
        break;
      }
      case observe: status_ = peach_txn_observe(txn_, node, row[11]); break;
      case domListen: {
        if (row[10] != sizeof(peach_dom_listen)) { status_ = PEACH_E_INVALID; break; }
        const auto listen = BridgeRecord(bytes + row[9], row[10]).read<peach_dom_listen>(0);
        const peach_node parent = resolve(row + 3, nodes_);
        const peach_node owner = resolve(row + 5, nodes_);
        const peach_node after = resolve(row + 7, nodes_);
        if (status_ == PEACH_OK)
          status_ = peach_txn_dom_listen(txn_, node, parent, owner, after, row[11], &listen);
        break;
      }
      case focus: {
        const peach_focus_record record{row[11], static_cast<int32_t>(row[3])};
        status_ = peach_txn_set_focus(txn_, node, &record);
        break;
      }
      case root: status_ = peach_surface_set_root(core_, surface_, node); break;
      case paragraph: {
        static_assert(sizeof(peach_paragraph_props) == 48);
        const auto props = BridgeRecord(bytes + row[9], row[10]).read<peach_paragraph_props>(0);
        status_ = row[10] == sizeof props && row[11] <= 1
            ? peach_txn_set_paragraph(txn_, node, row[11] ? nullptr : &props) : PEACH_E_INVALID;
        break;
      }
      case commit::list: {
#ifdef PEACH_STANDALONE_WASM_LISTS
        ListRecord props(bytes + row[9], row[10]);
        status_ = props.valid ? peach_txn_list_set(txn_, node, &props.value) : PEACH_E_INVALID;
#else
        status_ = peach_txn_list_set_record(txn_, node, bytes + row[9], row[10]);
#endif
        break;
      }
      case listBind:
#ifndef PEACH_STANDALONE_WASM_LISTS
        if (row[10]) {
          status_ = peach_txn_list_transition(txn_, node, row[11], bytes + row[9], row[10]);
          break;
        }
#endif
        status_ = peach_txn_list_bind(txn_, node, row[11]);
        break;
      default: status_ = PEACH_E_INVALID; break;
    }
  }

  peach_core* core_;
  peach_surface surface_;
  bool insertBefore_;
  std::vector<NativeContainerCommand>* containers_;
  bool sharedCssText_;
  const ScrollCommitObserver* scrollObserver_;
  peach_txn* txn_ = nullptr;
  peach_status status_ = PEACH_OK;
  size_t staged_ = 0;
  std::vector<peach_node> nodes_;
  std::vector<peach_recognizer> recognizers_;
  std::vector<peach_resource> resources_, releases_;
  std::unordered_map<uint32_t, Template> templates_;
  std::vector<peach_command> structure_;
  bool detaching_ = true;
  peach_node responderToClear_ = PEACH_NODE_NONE;
};

template<class Host = commit::DefaultHost, class AllocateResult>
inline peach_status applyBridgeCommitWithHost(peach_core* core, peach_surface surface,
    const uint32_t* words, size_t length, const uint8_t* bytes, size_t byteLength,
    AllocateResult allocateResult, bool insertBefore,
    std::vector<NativeContainerCommand>* containers = nullptr, bool sharedCssText = false,
    const ScrollCommitObserver* scrollObserver = nullptr) {
  BridgeCommit<Host> commit(core, surface, insertBefore, containers, sharedCssText, scrollObserver);
  return commit.finish(words, length, bytes, byteLength, allocateResult);
}

}  // namespace peach
