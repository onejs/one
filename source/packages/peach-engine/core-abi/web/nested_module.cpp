#include <emscripten/emscripten.h>

#include <memory>
#include <vector>

#include "../../native/core/input/nested_scroll.h"

extern "C" {
peach_node peach_nested_parent(int index, peach_node node);
void peach_nested_origin(int index, peach_node node, double* point);
void peach_nested_invoke(int index, const peach_nested_scroll_event* event, peach_nested_scroll_result* result);
}

namespace {
class Host final : public peach::input::NestedScrolling::Host {
 public:
  explicit Host(int index) : index_(index) {}
  peach_node parent(peach_node node) override { return peach_nested_parent(index_, node); }
  peach::input::NestedScrolling::Point origin(peach_node node) override {
    double point[2]{};
    peach_nested_origin(index_, node, point);
    return {point[0], point[1]};
  }
  void invoke(const peach_nested_scroll_event& event, peach_nested_scroll_result& result) override {
    peach_nested_invoke(index_, &event, &result);
  }

 private:
  int index_;
};
struct Core {
  struct Record { peach_nested_scroll_event event; peach_nested_scroll_result result; };
  peach::input::NestedScrolling nested;
  Host host;
  std::vector<std::unique_ptr<Record>> buffers;
  size_t depth = 0;
  explicit Core(int index) : host(index) {}
};
std::vector<std::unique_ptr<Core>> cores;
}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE int peach_nested_create() {
  for (size_t i = 0; i < cores.size(); ++i)
    if (!cores[i]) { cores[i] = std::make_unique<Core>(static_cast<int>(i)); return static_cast<int>(i); }
  const int index = static_cast<int>(cores.size());
  cores.push_back(std::make_unique<Core>(index));
  return index;
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_nested_destroy(int index) {
  auto& core = *cores[index];
  core.nested.clear(core.host);
  cores[index].reset();
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_nested_clear(int index) {
  auto& core = *cores[index];
  core.nested.clear(core.host);
}
extern "C" EMSCRIPTEN_KEEPALIVE void* peach_nested_push(int index) {
  auto& core = *cores[index];
  if (core.buffers.size() == core.depth) core.buffers.push_back(std::make_unique<Core::Record>());
  auto* record = core.buffers[core.depth++].get();
  *record = {};
  return record;
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_nested_pop(int index) { --cores[index]->depth; }
extern "C" EMSCRIPTEN_KEEPALIVE void peach_nested_retire(int index, peach_node node) {
  auto& core = *cores[index];
  core.nested.retire(node, core.host);
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_nested_dispatch(int index, const peach_nested_scroll_event* request,
    peach_nested_scroll_result* result) {
  auto& core = *cores[index];
  return core.nested.dispatch(*request, *result, core.host);
}
