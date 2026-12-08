#pragma once

#include "../peach_core.h"

#include <cstdint>
#include <vector>

namespace peach::input {

class Responder {
 public:
  using Node = peach_node;
  enum class Phase { kStart = 0, kMove = 1 };
  enum class Action { kCapture = 0, kBubble = 1, kGrant = 2, kTerminationRequest = 3, kReject = 4, kTerminate = 5, kStart = 6, kMove = 7, kEnd = 8, kRelease = 9, kFinished = 10, kRawCapture = 11, kRawBubble = 12 };
  enum Reply { kFalse = 0, kTrue = 1, kStop = 2 };
  class Host {
   public:
    virtual Node parent(Node node) = 0;
    virtual void prepare(const std::vector<Node>& nodes, Phase phase) = 0;
    virtual int invoke(Node node, Action action, Phase phase) = 0;
    virtual void prepare_raw(const std::vector<Node>& nodes, std::vector<uint8_t>& listeners) = 0;
    virtual ~Host() = default;
  };

  Node current() const { return current_; }
  void clear() { current_ = 0; }
  void grant(Node node) { current_ = node; }
  Node negotiate(Node target, Phase phase, Host& host);
  void dispatch(int phase, Host& host);
  void dispatch_raw(int phase, const std::vector<Node>& candidates, Host& host);
  void complete(Node expected) { if (current_ == expected) clear(); }

 private:
  std::vector<Node> path(Node node, Host& host) const;
  Node current_ = 0;
};

}  // namespace peach::input
