#ifndef PEACH_REANIMATED_GRAPH_BINDINGS_H_
#define PEACH_REANIMATED_GRAPH_BINDINGS_H_

#include <cstring>
#include <set>
#include <string>
#include <emscripten/emscripten.h>
#include "../core/handle_table.h"
#include "../core/utf.h"
#include "animation_packet.h"
#include "reanimated_graph.h"

namespace peach_reanimated {
namespace packet = peach::animation_packet;

inline Value readValue(packet::Reader input) {
  switch (input.kind()) {
    case packet::False: return 0.;
    case packet::True: return 1.;
    case packet::Number: return input.read<double>();
    case packet::String: return peach::utf8(input.string());
    case packet::Array: {
      auto result = Value::list();
      const auto size = input.read<uint32_t>();
      result.array.reserve(size);
      for (uint32_t i = 0; i < size; ++i) result.array.push_back(readValue(input.value()));
      return result;
    }
    case packet::Object: {
      auto result = Value::dictionary();
      const auto size = input.read<uint32_t>();
      result.object.reserve(size);
      for (uint32_t i = 0; i < size; ++i) {
        auto key = peach::utf8(input.string());
        result.object.emplace_back(std::move(key), readValue(input.value()));
      }
      return result;
    }
    default: return {};
  }
}

inline void writeValue(packet::Bytes& bytes, const Value& input) {
  using packet::write;
  const auto at = bytes.size();
  write(bytes, uint32_t(0));
  switch (input.kind) {
    case Value::Null: write(bytes, uint32_t(packet::Null)); break;
    case Value::Number:
      write(bytes, uint32_t(packet::Number));
      write(bytes, input.number);
      break;
    case Value::String:
      write(bytes, uint32_t(packet::String));
      packet::writeString(bytes, peach::utf16(input.string));
      break;
    case Value::Array:
      write(bytes, uint32_t(packet::Array));
      write(bytes, uint32_t(input.array.size()));
      for (const auto& item : input.array) writeValue(bytes, item);
      break;
    case Value::Object:
      write(bytes, uint32_t(packet::Object));
      write(bytes, uint32_t(input.object.size()));
      for (const auto& [key, item] : input.object) {
        packet::writeString(bytes, peach::utf16(key));
        writeValue(bytes, item);
      }
      break;
  }
  const uint32_t size = bytes.size() - at - sizeof(uint32_t);
  std::memcpy(bytes.data() + at, &size, sizeof(size));
}

class NativeGraph {
 public:
  double command(int operation, int id, double argument) {
    failure.clear();
    const auto input = [] { return readValue(packet::Reader(packet::address(0)).value()); };
    double result = 0;
    switch (operation) {
      case 0: graph.create(id, input()); break;
      case 1: graph.drop(id); break;
      case 2: graph.connect(id, int(argument)); break;
      case 3: graph.disconnect(id, int(argument)); break;
      case 4: graph.connectView(id, int(argument)); break;
      case 5: graph.disconnectView(id); break;
      case 6: graph.setValue(id, input()); break;
      case 7:
        value.clear();
        writeValue(value, graph.getValue(id, argument));
        result = address(value);
        break;
      case 8: graph.event(id, input()); break;
      case 9: graph.validateEvent(id); break;
      case 10: {
        std::set<std::string> ui, native;
        const auto payload = input();
        for (const auto& name : payload.array[0].array) ui.insert(name.string);
        for (const auto& name : payload.array[1].array) native.insert(name.string);
        graph.configureProps(std::move(ui), std::move(native));
        break;
      }
      case 11: {
        const bool active = graph.step(argument);
        if (!graph.error.empty()) break;
        result = project(active);
        break;
      }
      case 12: return graph.pending();
      case 13: return project(false);
    }
    failure = graph.error;
    return result;
  }

  // the message of the last command that failed, empty when it succeeded
  std::string failure;

 private:
  Graph graph;
  packet::Bytes value, outputs;

  static double address(const packet::Bytes& bytes) {
    return static_cast<double>(reinterpret_cast<uintptr_t>(bytes.data()));
  }

  double project(bool active) {
    outputs.clear();
    const auto ready = graph.takeOutputs();
    packet::write(outputs, uint32_t(active));
    packet::write(outputs, uint32_t(ready.size()));
    for (const auto& output : ready) {
      packet::write(outputs, uint32_t(output.kind));
      packet::write(outputs, uint32_t(output.node));
      packet::write(outputs, uint32_t(output.view));
      writeValue(outputs, output.value);
    }
    return address(outputs);
  }
};

inline peach::HandleTable<NativeGraph> nativeGraphs;

}  // namespace peach_reanimated

// a graph's operations (typescript: ReanimatedGraphOp in nativeReanimatedContract.ts).
// an operation that fails leaves its message at peach_reanimated_graph_error
// until the next command; typescript throws it.
extern "C" EMSCRIPTEN_KEEPALIVE int peach_reanimated_graph_create() {
  return peach_reanimated::nativeGraphs.create();
}
extern "C" EMSCRIPTEN_KEEPALIVE double peach_reanimated_graph_command(int handle, int operation, int id,
                                                                      double argument) {
  return peach_reanimated::nativeGraphs[handle].command(operation, id, argument);
}
// the nul-terminated message of the last failed command, or 0 when it succeeded
extern "C" EMSCRIPTEN_KEEPALIVE const char* peach_reanimated_graph_error(int handle) {
  const auto& failure = peach_reanimated::nativeGraphs[handle].failure;
  return failure.empty() ? nullptr : failure.c_str();
}
extern "C" EMSCRIPTEN_KEEPALIVE void peach_reanimated_graph_release(int handle) {
  peach_reanimated::nativeGraphs.release(handle);
}
#endif
