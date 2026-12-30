#pragma once

#include "core.h"
#include "css.h"
#include "../../native/core/bridge_commit.h"

namespace peach {
namespace commit {

struct ClosureHost {
#ifndef PEACH_NO_CSS_CASCADE
  static constexpr bool kHasCss = true;
#else
  static constexpr bool kHasCss = false;
#endif
  using Template = peach_core_impl::StaticTemplate;
  static peach_core_impl::SurfaceScope enterSurface(peach_core* core, peach_surface surface) {
    return peach_core_impl::SurfaceScope(core, surface);
  }
  static void deferLayout(peach_txn* txn) { txn->deferLayout = true; }
  static void seen(peach_core* core) { ++core->css.seen; }
  static bool commitDetached(peach_txn* txn) { return peach_core_impl::txnCommitDetached(txn); }
  static peach_status retainDetached(peach_txn* txn, peach_node node) {
    return txn->txn.retainControllerRoot(node);
  }
  static peach_status stageRetirement(peach_txn* txn, peach_node root) {
    const auto status = peach_txn_remove(txn, root);
    if (status == PEACH_OK && txn->core->active->device.personality != PEACH_PERSONALITY_NONE)
      txn->retiringBranches.push_back(root);
    return status;
  }
#if defined(__APPLE__)
  static peach_status stageActivityVisibility(peach_txn* txn, peach_node node, uint32_t hidden) {
    return txn->txn.payload(peach_core_impl::kPayloadActivityVisibility, node, hidden, nullptr, 0);
  }
#endif
  static const Template* templateById(peach_core* core, uint32_t id) {
    const auto found = core->active->templates.find(id);
    return found != core->active->templates.end() ? &found->second : nullptr;
  }
  static void mergeTemplates(peach_core* core, std::unordered_map<uint32_t, Template>& next) {
    core->active->templates.merge(next);
  }
  static peach_status stageCssElement(peach_txn* txn, peach_node node, const uint8_t* bytes,
      size_t byteLength, uint32_t offset, uint32_t length) {
#ifndef PEACH_NO_CSS_CASCADE
    return peach_core_impl::cssStageCommitElement(txn, node, {bytes, byteLength}, offset, length);
#else
    (void)txn; (void)node; (void)bytes; (void)byteLength; (void)offset; (void)length;
    return PEACH_E_STATE;
#endif
  }
};

}  // namespace commit

template<class AllocateResult>
inline peach_status applyBridgeCommit(peach_core* core, peach_surface surface,
    const uint32_t* words, size_t length, const uint8_t* bytes, size_t byteLength,
    AllocateResult allocateResult, bool insertBefore,
    std::vector<NativeContainerCommand>* containers = nullptr, bool sharedCssText = false,
    const ScrollCommitObserver* scrollObserver = nullptr) {
  return applyBridgeCommitWithHost<commit::ClosureHost>(core, surface, words, length, bytes,
      byteLength, allocateResult, insertBefore, containers, sharedCssText, scrollObserver);
}

inline peach_status applyBridgeCommit(peach_core* core, peach_surface surface,
    const uint32_t* words, size_t length, const uint8_t* bytes, size_t byteLength,
    std::vector<uint32_t>& result, bool insertBefore) {
  return applyBridgeCommit(core, surface, words, length, bytes, byteLength,
      [&](size_t count) { result.resize(count); return result.data(); }, insertBefore);
}

}  // namespace peach
