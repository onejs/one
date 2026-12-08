#pragma once

#include "../peach_core_vector.h"
#include "../../native/paint/svg_path_data.h"
#include <list>
#include <memory>
#include <unordered_map>

namespace peach_vector {
class PathCommands {
  using Words = std::vector<double>;
  using Result = std::shared_ptr<const Words>;
  using Order = std::list<const std::string*>;
  struct Entry {
    Result words;
    size_t bytes;
    Order::iterator position;
  };
  Order order_;
  std::unordered_map<std::string, Entry> entries_;
  size_t bytes_ = 0;

public:
  PathCommands() = default;
  PathCommands(const PathCommands&) = delete;
  PathCommands& operator=(const PathCommands&) = delete;

  Result get(std::string data) {
    auto found = entries_.find(data);
    if (found != entries_.end()) {
      order_.splice(order_.end(), order_, found->second.position);
      return found->second.words;
    }

    auto words = std::make_shared<Words>();
    using namespace peach_svg::path_data;
    if (auto segments = parsePath(data, true)) {
      absolute(*segments);
      unshort(*segments);
      unarc(*segments);
      double x = 0, y = 0, startX = 0, startY = 0;
      for (const auto& segment : *segments) {
        const auto& args = segment.params;
        peach_vector_op op;
        switch (segment.cmd) {
          case 'M': op = PEACH_VECTOR_MOVE; break;
          case 'L': op = PEACH_VECTOR_LINE; break;
          case 'Q': op = PEACH_VECTOR_QUAD; break;
          case 'C': op = PEACH_VECTOR_CUBIC; break;
          case 'Z': op = PEACH_VECTOR_CLOSE; break;
          case 'H': case 'V': op = PEACH_VECTOR_LINE; break;
          default: return {};
        }
        words->push_back(op);
        if (segment.cmd == 'H' || segment.cmd == 'V') {
          words->insert(words->end(), {2, segment.cmd == 'H' ? args[0] : x,
                                          segment.cmd == 'V' ? args[0] : y});
        } else {
          words->push_back(double(args.size()));
          words->insert(words->end(), args.begin(), args.end());
        }
        advance(segment, x, y, startX, startY);
      }
    }

    constexpr size_t budget = 512 * 1024;
    const size_t bytes = sizeof(Entry) + sizeof(std::string) + data.capacity() +
                         sizeof(Words) + words->capacity() * sizeof(double);
    if (bytes <= budget) {
      while (bytes_ > budget - bytes) {
        auto oldest = entries_.find(*order_.front());
        bytes_ -= oldest->second.bytes;
        order_.pop_front();
        entries_.erase(oldest);
      }
      auto item = entries_.emplace(std::move(data), Entry{words, bytes, {}}).first;
      item->second.position = order_.insert(order_.end(), &item->first);
      bytes_ += bytes;
    }
    return words;
  }
};
}
