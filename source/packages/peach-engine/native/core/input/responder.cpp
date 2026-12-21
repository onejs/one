#include "responder.h"

namespace peach::input {

std::vector<Responder::Node> Responder::path(Node node, Host& host) const {
  std::vector<Node> result;
  for (int steps = 0; node && steps < 512; node = host.parent(node), ++steps)
    result.push_back(node);
  return result;
}

Responder::Node Responder::negotiate(Node target, Phase phase, Host& host) {
  if (!target) return current_;
  auto candidates = path(target, host);
  if (current_) {
    const auto held = path(current_, host);
    size_t common = candidates.size(), other = held.size();
    while (common && other && candidates[common - 1] == held[other - 1]) {
      --common;
      --other;
    }
    if (common < candidates.size() && candidates[common] == current_) ++common;
    candidates.erase(candidates.begin(), candidates.begin() + common);
  }
  host.prepare(candidates, phase);

  Node candidate = 0;
  bool stopped = false;
  for (auto it = candidates.rbegin(); it != candidates.rend(); ++it) {
    const int reply = host.invoke(*it, Action::kCapture, phase);
    if (reply & kTrue) {
      candidate = *it;
      break;
    }
    if (reply & kStop) {
      stopped = true;
      break;
    }
  }
  if (!candidate && !stopped)
    for (const Node node : candidates) {
      const int reply = host.invoke(node, Action::kBubble, phase);
      if (reply & kTrue) {
        candidate = node;
        break;
      }
      if (reply & kStop) break;
    }
  if (!candidate || candidate == current_) return current_;

  // react fabric calls grant before asking the held responder to terminate.
  const Node previous = current_;
  host.invoke(candidate, Action::kGrant, phase);
  if (previous && !(host.invoke(previous, Action::kTerminationRequest, phase) & kTrue)) {
    host.invoke(candidate, Action::kReject, phase);
    return current_;
  }
  if (previous) host.invoke(previous, Action::kTerminate, phase);
  current_ = candidate;
  return current_;
}

void Responder::dispatch(int phase, Host& host) {
  if (!current_) return;
  if (phase == 0 || phase == 1) {
    host.invoke(current_, phase == 0 ? Action::kStart : Action::kMove, Phase::kStart);
    return;
  }
  if (phase == 2 || phase == 3) host.invoke(current_, Action::kEnd, Phase::kStart);
  const Node held = current_;
  if (!held) return;
  host.invoke(held, phase == 3 || phase == 5 ? Action::kTerminate : Action::kRelease, Phase::kStart);
  host.invoke(held, Action::kFinished, Phase::kStart);
  complete(held);
}

void Responder::dispatch_raw(int phase, const std::vector<Node>& candidates, Host& host) {
  std::vector<uint8_t> listeners(candidates.size());
  host.prepare_raw(candidates, listeners);
  dispatch(phase, host);
  for (size_t index = candidates.size(); index-- > 0;)
    if ((listeners[index] & 1) &&
        (host.invoke(candidates[index], Action::kRawCapture, Phase::kStart) & kStop)) return;
  for (size_t index = 0; index < candidates.size(); ++index)
    if ((listeners[index] & 2) &&
        (host.invoke(candidates[index], Action::kRawBubble, Phase::kStart) & kStop)) return;
}

}  // namespace peach::input
