#ifndef PEACH_REANIMATED_GRAPH_H_
#define PEACH_REANIMATED_GRAPH_H_

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

// reanimated's legacy native graph, independent of react-native Animated's
// drive protocol. source: react-native-reanimated 2.14.4 ios/Nodes and
// REANodesManager.m. upstream javascript authors the graph and animations;
// this owner evaluates only the native nodes it sends.
namespace peach_reanimated {

struct Value {
  enum Kind { Null, Number, String, Array, Object } kind = Null;
  double number = 0;
  std::string string;
  std::vector<Value> array;
  std::vector<std::pair<std::string, Value>> object;

  Value() = default;
  Value(double n) : kind(Number), number(n) {}
  Value(const char* s) : kind(String), string(s) {}
  Value(std::string s) : kind(String), string(std::move(s)) {}
  static Value list(std::vector<Value> values = {}) {
    Value v; v.kind = Array; v.array = std::move(values); return v;
  }
  static Value dictionary(std::vector<std::pair<std::string, Value>> values = {}) {
    Value v; v.kind = Object; v.object = std::move(values); return v;
  }
  const Value& at(const std::string& key) const {
    for (const auto& entry : object) if (entry.first == key) return entry.second;
    static const Value nil;
    return nil;
  }
  void put(const std::string& key, Value value) {
    for (auto& entry : object) if (entry.first == key) {
      entry.second = std::move(value); return;
    }
    object.emplace_back(key, std::move(value));
  }
  double numeric() const {
    if (kind == String) return std::strtod(string.c_str(), nullptr);
    return kind == Number ? number : 0;
  }
  std::string text() const {
    if (kind == String) return string;
    if (kind != Number) return {};
    char buffer[64];
    // nsnumber.stringValue's double representation on darwin.
    std::snprintf(buffer, sizeof(buffer), "%.16g", number);
    return buffer;
  }
};

struct Output {
  enum Kind { Props, Call, PropsChange, Debug } kind;
  int node;
  int view;
  Value value;
};

struct Node {
  int id;
  Value config;
  std::string type;
  Value stored;
  int view = -1;
  bool running = false;
  std::vector<std::shared_ptr<Node>> children;
  std::map<std::string, unsigned long long> lastLoop;
  std::map<std::string, Value> memo;
  struct Argument { int id; std::string caller; };
  std::vector<Argument> arguments;
};

class Graph {
 public:
  std::string error;

  ~Graph() {
    // authored child cycles must not retain native nodes after the evaluation.
    for (const auto& weak : allocated) if (auto n = weak.lock()) n->children.clear();
  }

  bool create(int id, Value config) {
    error.clear();
    if (config.kind != Value::Object) return fail("expected a node config");
    const auto type = config.at("type").string;
    static const std::set<std::string> types = {
      "props", "style", "transform", "value", "block", "cond", "op", "set",
      "debug", "clock", "clockStart", "clockStop", "clockTest", "call",
      "bezier", "event", "always", "concat", "param", "func", "callfunc"
    };
    if (!types.count(type)) return fail("unsupported node type: " + type);
    if (!validate(type, config)) return false;
    auto n = std::make_shared<Node>();
    n->id = id; n->config = std::move(config); n->type = type;
    n->stored = n->config.at("value");
    allocated.push_back(n);
    // REANodesManager replaces the dictionary entry on duplicate creation.
    // connections retain the old node object, as NSMutableArray does upstream.
    nodes[id] = std::move(n);
    return true;
  }

  void drop(int id) {
    error.clear();
    const auto found = nodes.find(id);
    if (found == nodes.end()) return;
    auto n = found->second;
    n->view = -1;
    n->running = false;
    clocks.erase(std::remove(clocks.begin(), clocks.end(), n), clocks.end());
    updated.erase(std::remove(updated.begin(), updated.end(), n), updated.end());
    nodes.erase(found);
    n.reset();
    allocated.erase(std::remove_if(allocated.begin(), allocated.end(),
      [](const std::weak_ptr<Node>& node) { return node.expired(); }), allocated.end());
  }

  bool connect(int parent, int child) {
    error.clear();
    auto p = require(parent), c = require(child);
    if (!p || !c) return false;
    p->children.push_back(c);
    reschedule(c);
    return true;
  }

  bool disconnect(int parent, int child) {
    error.clear();
    auto p = require(parent), c = require(child);
    if (!p || !c) return false;
    p->children.erase(std::remove(p->children.begin(), p->children.end(), c), p->children.end());
    return true;
  }

  bool connectView(int id, int view) {
    error.clear();
    auto n = require(id);
    if (!n) return false;
    if (n->type != "props") return fail("view connection requires a props node");
    n->view = view;
    reschedule(n);
    return true;
  }

  bool disconnectView(int id) {
    error.clear();
    auto n = require(id);
    if (!n) return false;
    n->view = -1;
    return true;
  }

  bool setValue(int id, Value value) {
    error.clear();
    return assign(require(id), std::move(value));
  }

  Value getValue(int id, double timestamp) {
    error.clear();
    now = timestamp;
    auto n = require(id);
    return n ? value(n) : Value();
  }

  bool validateEvent(int id) {
    error.clear();
    auto n = require(id);
    if (!n) return false;
    if (n->type != "event") return fail("event connection requires an event node");
    return true;
  }

  bool event(int id, const Value& payload) {
    if (!validateEvent(id)) return false;
    const auto n = lookup(id);
    for (const auto& mapping : n->config.at("argMapping").array) {
      Value input = payload;
      for (size_t i = 0; i + 1 < mapping.array.size(); ++i) {
        // take a copy before replacing the object containing that field.
        Value next = input.at(mapping.array[i].string);
        input = std::move(next);
      }
      if (!assign(require(static_cast<int>(mapping.array.back().number)), std::move(input)))
        return false;
    }
    return true;
  }

  void configureProps(std::set<std::string> ui, std::set<std::string> native) {
    uiProps = std::move(ui); nativeProps = std::move(native);
  }

  // clock callbacks are copied before execution upstream; a clock started by
  // this pass first invalidates its dependants on the next display tick.
  bool step(double timestamp) {
    error.clear();
    now = timestamp;
    const auto active = clocks;
    for (const auto& n : active) if (n->running) mark(n);
    std::set<std::shared_ptr<Node>> visited;
    std::vector<std::shared_ptr<Node>> finals;
    for (size_t i = 0; i < updated.size() && error.empty(); ++i) {
      visit(updated[i], visited, finals);
      if (i + 1 == updated.size()) {
        while (!finals.empty() && error.empty()) {
          auto n = finals.back(); finals.pop_back();
          if (n->type != "props" || n->view >= 0) value(n);
        }
      }
    }
    updated.clear();
    ++loop;
    return !clocks.empty();
  }

  bool pending() const { return !updated.empty() || !clocks.empty(); }
  std::vector<Output> takeOutputs() {
    std::vector<Output> result; result.swap(outputs); return result;
  }

 private:
  std::map<int, std::shared_ptr<Node>> nodes;
  std::vector<std::shared_ptr<Node>> clocks;
  std::vector<std::weak_ptr<Node>> allocated;
  std::vector<std::shared_ptr<Node>> updated;
  std::vector<Output> outputs;
  std::set<std::string> uiProps, nativeProps;
  std::string call;
  unsigned long long loop = 1;
  double now = 0;

  bool fail(const std::string& message) {
    if (error.empty()) error = "Reanimated: " + message;
    return false;
  }
  std::shared_ptr<Node> require(int id) {
    const auto it = nodes.find(id);
    if (it != nodes.end()) return it->second;
    fail("node " + std::to_string(id) + " does not exist");
    return nullptr;
  }
  std::shared_ptr<Node> lookup(int id) {
    const auto it = nodes.find(id);
    return it == nodes.end() ? nullptr : it->second;
  }
  bool reference(const Value& v) {
    return v.kind == Value::Number && std::isfinite(v.number) &&
      std::floor(v.number) == v.number && v.number >= 0 && v.number <= 2147483647;
  }
  bool validate(const std::string& type, const Value& c) {
    std::vector<std::string> refs;
    if (type == "always" || type == "func") refs = {"what"};
    else if (type == "set") refs = {"what", "value"};
    else if (type == "debug") refs = {"value"};
    else if (type == "bezier") refs = {"input"};
    else if (type == "cond") refs = {"cond", "ifBlock"};
    else if (type == "clockStart" || type == "clockStop" || type == "clockTest") refs = {"clock"};
    else if (type == "callfunc") refs = {"what"};
    for (const auto& key : refs) if (!reference(c.at(key))) return fail("invalid " + key + " reference");
    if (type == "cond" && c.at("elseBlock").kind != Value::Null && !reference(c.at("elseBlock")))
      return fail("invalid elseBlock reference");
    std::vector<std::string> arrays;
    if (type == "block") arrays = {"block"};
    else if (type == "op" || type == "concat" || type == "call") arrays = {"input"};
    else if (type == "callfunc") arrays = {"args", "params"};
    for (const auto& key : arrays) {
      if (c.at(key).kind != Value::Array) return fail("expected " + key + " references");
      for (const auto& v : c.at(key).array) if (!reference(v)) return fail("invalid " + key + " reference");
    }
    if (type == "callfunc" && c.at("args").array.size() != c.at("params").array.size())
      return fail("function argument count differs from parameter count");
    if (type == "props" || type == "style") {
      const auto& map = c.at(type);
      if (map.kind != Value::Object) return fail("expected " + type + " map");
      for (const auto& entry : map.object) if (!reference(entry.second)) return fail("invalid property reference");
    }
    if (type == "transform") {
      if (c.at("transform").kind != Value::Array) return fail("expected transform array");
      for (const auto& entry : c.at("transform").array) {
        if (entry.at("property").kind != Value::String) return fail("invalid transform property");
        if (entry.at("nodeID").kind != Value::Null && !reference(entry.at("nodeID")))
          return fail("invalid transform reference");
      }
    }
    if (type == "event") {
      if (c.at("argMapping").kind != Value::Array) return fail("expected event mapping");
      for (const auto& path : c.at("argMapping").array) {
        if (path.kind != Value::Array || path.array.empty() || !reference(path.array.back()))
          return fail("invalid event target");
        for (size_t i = 0; i + 1 < path.array.size(); ++i)
          if (path.array[i].kind != Value::String) return fail("invalid event path");
      }
    }
    if (type == "op") {
      const auto op = c.at("op").string;
      static const std::set<std::string> unary = {"sqrt", "log", "sin", "cos", "tan", "acos", "asin", "atan", "exp", "round", "abs", "ceil", "floor", "not", "defined"};
      static const std::set<std::string> binary = {"lessThan", "eq", "greaterThan", "lessOrEq", "greaterOrEq", "neq"};
      static const std::set<std::string> reduce = {"add", "sub", "multiply", "divide", "pow", "modulo", "max", "min", "and", "or"};
      const size_t required = binary.count(op) ? 2 : 1;
      if (!unary.count(op) && !binary.count(op) && !reduce.count(op)) return fail("unsupported operator: " + op);
      if (c.at("input").array.size() < required) return fail("operator has too few inputs");
    }
    if (type == "bezier") for (const auto& key : {"mX1", "mY1", "mX2", "mY2"})
      if (c.at(key).kind != Value::Number || !std::isfinite(c.at(key).number)) return fail("invalid bezier control point");
    return true;
  }
  void mark(const std::shared_ptr<Node>& n) { updated.push_back(n); }
  void reschedule(const std::shared_ptr<Node>& n) { n->lastLoop[call] = 0; mark(n); }
  void visit(const std::shared_ptr<Node>& n, std::set<std::shared_ptr<Node>>& visited,
             std::vector<std::shared_ptr<Node>>& finals) {
    if (!visited.insert(n).second) return;
    for (const auto& child : n->children) visit(child, visited, finals);
    if (n->type == "props" || n->type == "always") finals.push_back(n);
  }
  Value ref(const Value& id) { return value(lookup(static_cast<int>(id.number))); }
  Value value(const std::shared_ptr<Node>& n) {
    if (!n || !error.empty()) return {};
    if (n->lastLoop[call] < loop) {
      // mark before evaluating, including when an authored set reaches back
      // into this same graph in the current update loop.
      n->lastLoop[call] = loop;
      n->memo[call] = evaluate(n);
    }
    return n->memo[call];
  }
  bool assign(const std::shared_ptr<Node>& n, Value v) {
    if (!n) return false;
    if (n->type == "param") {
      if (n->arguments.empty()) return fail("parameter has no call context");
      const auto arg = n->arguments.back();
      const auto previous = call;
      call = arg.caller;
      const bool ok = assign(require(arg.id), v);
      call = previous;
      if (!ok) return false;
    } else if (n->type == "value") n->stored = v;
    else return fail("set target is not a value or parameter node");
    n->memo[call] = std::move(v);
    mark(n);
    return true;
  }
  std::shared_ptr<Node> clock(std::shared_ptr<Node> n) {
    std::set<std::shared_ptr<Node>> seen;
    while (n && n->type == "param") {
      if (n->arguments.empty() || !seen.insert(n).second) { fail("invalid clock parameter"); return nullptr; }
      n = require(n->arguments.back().id);
    }
    if (n && n->type != "clock") { fail("clock operation requires a clock"); return nullptr; }
    return n;
  }
  Value evaluate(const std::shared_ptr<Node>& n) {
    const auto& c = n->config;
    const auto& t = n->type;
    if (t == "value") return n->stored;
    if (t == "param") {
      if (n->arguments.empty()) return {};
      const auto arg = n->arguments.back();
      const auto previous = call; call = arg.caller;
      auto result = value(lookup(arg.id)); call = previous; return result;
    }
    if (t == "clock") return now;
    if (t == "clockStart" || t == "clockStop" || t == "clockTest") {
      auto target = clock(require(static_cast<int>(c.at("clock").number)));
      if (!target) return {};
      if (t == "clockTest") return target->running ? 1. : 0.;
      if (t == "clockStart" && !target->running) {
        target->running = true;
        clocks.push_back(target);
      } else if (t == "clockStop") {
        target->running = false;
        clocks.erase(std::remove(clocks.begin(), clocks.end(), target), clocks.end());
      }
      return 0.;
    }
    if (t == "block") {
      Value result;
      for (const auto& id : c.at("block").array) result = ref(id);
      return result;
    }
    if (t == "cond") return ref(c.at("cond")).numeric() ? ref(c.at("ifBlock")) :
      (c.at("elseBlock").kind == Value::Null ? Value(0.) : ref(c.at("elseBlock")));
    if (t == "set") {
      auto result = ref(c.at("value"));
      assign(require(static_cast<int>(c.at("what").number)), result);
      return result;
    }
    if (t == "always") { ref(c.at("what")); return 0.; }
    if (t == "func") return ref(c.at("what"));
    if (t == "callfunc") {
      std::vector<std::shared_ptr<Node>> params;
      for (const auto& id : c.at("params").array) {
        auto p = require(static_cast<int>(id.number));
        if (!p || p->type != "param") { fail("function requires parameter nodes"); return {}; }
        params.push_back(p);
      }
      const auto previous = call;
      for (size_t i = 0; i < params.size(); ++i)
        params[i]->arguments.push_back({static_cast<int>(c.at("args").array[i].number), previous});
      call += "/" + std::to_string(n->id);
      auto result = ref(c.at("what"));
      call = previous;
      for (const auto& p : params) p->arguments.pop_back();
      return result;
    }
    if (t == "op") return operate(c);
    if (t == "bezier") return bezier(ref(c.at("input")).numeric(), c);
    if (t == "concat") {
      std::string result;
      for (const auto& id : c.at("input").array) result += ref(id).text();
      return result;
    }
    if (t == "call") {
      auto args = Value::list();
      for (const auto& id : c.at("input").array) args.array.push_back(ref(id));
      outputs.push_back({Output::Call, n->id, -1, std::move(args)});
      return 0.;
    }
    if (t == "debug") {
      auto result = ref(c.at("value"));
      outputs.push_back({Output::Debug, n->id, -1, Value::list({c.at("message"), result})});
      return result;
    }
    if (t == "transform") {
      auto result = Value::list();
      for (const auto& entry : c.at("transform").array)
        result.array.push_back(Value::dictionary({{entry.at("property").string,
          entry.at("nodeID").kind == Value::Null ? entry.at("value") : ref(entry.at("nodeID"))}}));
      return result;
    }
    if (t == "style") {
      auto result = Value::dictionary();
      for (const auto& entry : c.at("style").object) result.put(entry.first, ref(entry.second));
      return result;
    }
    if (t == "props") {
      auto native = Value::dictionary(), js = Value::dictionary();
      auto add = [&](const std::string& key, const Value& v) {
        if (uiProps.count(key) || nativeProps.count(key)) native.put(key, v);
        else js.put(key, v);
      };
      for (const auto& entry : c.at("props").object) {
        auto input = lookup(static_cast<int>(entry.second.number));
        const auto v = value(input);
        if (input && input->type == "style") for (const auto& style : v.object) add(style.first, style.second);
        else add(entry.first, v);
      }
      if (n->view >= 0) {
        if (!native.object.empty()) outputs.push_back({Output::Props, n->id, n->view, std::move(native)});
        if (!js.object.empty()) outputs.push_back({Output::PropsChange, n->id, n->view, std::move(js)});
      }
      return 0.;
    }
    // an event is an input owner; REANode's default evaluate returns zero.
    return 0.;
  }

  Value operate(const Value& c) {
    const auto& inputs = c.at("input").array;
    const auto op = c.at("op").string;
    auto first = ref(inputs[0]);
    double a = first.numeric();
    if (op == "defined") return first.kind != Value::Null && !(first.kind == Value::Number && std::isnan(a)) ? 1. : 0.;
    if (op == "not") return !a ? 1. : 0.;
    if (op == "sqrt") return std::sqrt(a);
    if (op == "log") return std::log(a);
    if (op == "sin") return std::sin(a);
    if (op == "cos") return std::cos(a);
    if (op == "tan") return std::tan(a);
    if (op == "acos") return std::acos(a);
    if (op == "asin") return std::asin(a);
    if (op == "atan") return std::atan(a);
    if (op == "exp") return std::exp(a);
    if (op == "round") return std::round(a);
    if (op == "abs") return std::fabs(a);
    if (op == "ceil") return std::ceil(a);
    if (op == "floor") return std::floor(a);
    for (size_t i = 1; i < inputs.size(); ++i) {
      // and/or preserve native short circuiting, including side effects.
      if (op == "and" && !a) return 0.;
      if (op == "or" && a) return 1.;
      const double b = ref(inputs[i]).numeric();
      if (op == "add") a += b;
      else if (op == "sub") a -= b;
      else if (op == "multiply") a *= b;
      else if (op == "divide") a /= b;
      else if (op == "pow") a = std::pow(a, b);
      else if (op == "modulo") a = std::fmod(std::fmod(a, b) + b, b);
      else if (op == "min") a = a < b ? a : b;
      else if (op == "max") a = a > b ? a : b;
      else if (op == "and" || op == "or") a = b != 0 ? 1. : 0.;
      else if (op == "lessThan") return a < b ? 1. : 0.;
      else if (op == "eq") return a == b ? 1. : 0.;
      else if (op == "greaterThan") return a > b ? 1. : 0.;
      else if (op == "lessOrEq") return a <= b ? 1. : 0.;
      else if (op == "greaterOrEq") return a >= b ? 1. : 0.;
      else if (op == "neq") return a != b ? 1. : 0.;
    }
    return op == "and" || op == "or" ? Value(a != 0 ? 1. : 0.) : Value(a);
  }

  static double bezier(double x, const Value& c) {
    const double cx = 3 * c.at("mX1").number, bx = 3 * (c.at("mX2").number - c.at("mX1").number) - cx, ax = 1 - cx - bx;
    const double cy = 3 * c.at("mY1").number, by = 3 * (c.at("mY2").number - c.at("mY1").number) - cy, ay = 1 - cy - by;
    auto sample = [&](double t) { return ((ax * t + bx) * t + cx) * t; };
    double t = x;
    bool solved = false;
    for (int i = 0; i < 8; ++i) {
      const double delta = sample(t) - x;
      if (std::fabs(delta) < 1e-5) { solved = true; break; }
      const double derivative = (3 * ax * t + 2 * bx) * t + cx;
      if (std::fabs(derivative) < 1e-6) break;
      t -= delta / derivative;
    }
    if (!solved) {
      double low = 0, high = 1; t = x;
      if (t < low) t = low;
      else if (t > high) t = high;
      else while (low < high) {
        const double at = sample(t);
        if (std::fabs(at - x) < 1e-5) break;
        if (x > at) low = t; else high = t;
        const double next = (high - low) * .5 + low;
        if (next == t) break;
        t = next;
      }
    }
    return ((ay * t + by) * t + cy) * t;
  }
};

}  // namespace peach_reanimated
#endif
