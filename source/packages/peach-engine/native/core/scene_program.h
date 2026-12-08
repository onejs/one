#ifndef PEACH_CORE_SCENE_PROGRAM_H_
#define PEACH_CORE_SCENE_PROGRAM_H_

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <array>
#include <cstdint>
#include <memory>
#include "services/service_value.h"

namespace peach_scene_program {

struct Member { std::string key; int value; bool enumerable; };
struct Value {
  int kind = 0;
  double number = 0;
  std::string text;
  std::vector<Member> members;
  std::vector<int> elements;
  bool object() const { return kind == 5 || kind == 6; }
  bool truthy() const {
    if (kind == 0 || kind == 1) return false;
    if (kind == 2 || kind == 4 || kind == 7) return number != 0 && !std::isnan(number);
    return kind == 3 ? !text.empty() : true;
  }
  int get(const std::string& key) const {
    for (const auto& member : members) if (member.key == key) return member.value;
    return 0;
  }
  bool has(const std::string& key) const {
    for (const auto& member : members) if (member.key == key) return true;
    return false;
  }
};

using Indexes = std::vector<std::pair<std::string, double>>;
using Strings = std::vector<std::string>;
using Numbers = std::vector<double>;
const Indexes& geometryFields();
const Indexes& frameFields();

inline void set(Indexes& indexes, const std::string& key, double value) {
  for (auto& entry : indexes) if (entry.first == key) { entry.second = value; return; }
  indexes.emplace_back(key, value);
}
inline double get(const Indexes& indexes, const std::string& key, double absent = -1) {
  for (const auto& entry : indexes) if (entry.first == key) return entry.second;
  return absent;
}
inline bool includes(const Strings& strings, const std::string& key) {
  return std::find(strings.begin(), strings.end(), key) != strings.end();
}
inline void add(Strings& strings, const std::string& key) {
  if (!includes(strings, key)) strings.push_back(key);
}

struct Atom {
  std::string key;
  int reference = 0;
  int lane = -1;
  std::string unit;
};
using Atoms = std::vector<Atom>;

struct Plan {
  std::string error;
  Numbers writes, txIndexes, tyIndexes, objectIndexes, layoutStyle, glass, reach;
  Indexes styleLanes, layoutStyleIndexes, glassIndexes, glassRectIndexes, valueReaderIndexes;
  std::vector<std::pair<std::string, Indexes>> nestedReaderIndexes;
  Strings keys, objectKeys, parameterKeys;
  Atoms layoutFrame;
  std::vector<std::pair<int, double>> initialFrame;
  std::vector<Atoms> transform;
  bool hasLayoutFrame = false, hasTransform = false, geometry = false;
  bool translates = false, filterBlur = false;
  double txBase = 0, tyBase = 0;
  int fillIndex = -1, glassOpacityIndex = -1;
};

struct LaneWriter {
  Strings keys, objectKeys, parameterKeys, styleReaderKeys;
  Numbers writes;
  std::vector<int32_t> txIndexes, tyIndexes, objectIndexes, layoutStyle, glass, reach;
  Indexes layoutStyleIndexes, glassIndexes, glassRectIndexes, valueReaderIndexes;
  std::vector<std::pair<std::string, Indexes>> nestedReaderIndexes;
  std::vector<std::pair<int, double>> initialFrame;
  double txBase = 0, tyBase = 0;
  int glassOpacityIndex = -1;
  int fillIndex = -1, borderColor = -1;
  std::array<int,4> edgeColors{-1,-1,-1,-1};
  bool geometry = false, layoutFrame = false, transform = false, translates = false, filterBlur = false;

  explicit LaneWriter(Plan& plan);
};

std::shared_ptr<const LaneWriter> laneWriter(int handle);
void dropLaneWriter(int handle);

// a shared lane writer handle; the last copy drops the writer
class LaneWriterHold {
 public:
  LaneWriterHold() = default;
  explicit LaneWriterHold(int handle)
      : handle_(handle ? std::shared_ptr<const int>(new int(handle), [](const int* id) {
          dropLaneWriter(*id);
          delete id;
        }) : nullptr) {}
  int id() const { return handle_ ? *handle_ : 0; }

 private:
  std::shared_ptr<const int> handle_;
};

// the lane program of a presentation template over its slots, folding `folded` keys and holding
// `held` insets. readers describes the lanes a browser style reads:
// {styleLanes:{key:lane}, filterBlur, transform:[{lanes:{key:[lane,unit]}, values:{key:value}}]|null}
struct CompiledLane {
  std::string error;
  LaneWriterHold writer;
  int rectCount = 0, glassCount = 0;
  bool glassOpacity = false, layoutFrame = false;
  Strings layoutKeys;
  peach::services::Value readers;
};
CompiledLane compileLane(const peach::services::Value& tpl, const Numbers& slots,
                         const Strings& folded, const Strings& held);

struct Glass {
  bool valid = false;
  Numbers pairs, objectIndexes;
  Indexes indexes;
};

class Compiler {
 public:
  std::vector<Value> values;
  Numbers slots;
  Strings folded, held;
  Plan compile();

 private:
  const Value& value(int id) const { return values[id]; }
  const Value& property(int id, const std::string& key) const { return value(value(id).get(key)); }
  bool marker(int id) const {
    return value(id).object() && property(id, "__sootsimAnimatedSlot").kind == 2;
  }
  const Value& unit(int id) const {
    const Value& suffix = property(id, "suffix");
    return suffix.truthy() ? suffix : property(id, "unit");
  }
  static bool equals(const Value& value, const std::string& text) {
    return value.kind == 3 && value.text == text;
  }
  int slot(double id) const {
    const auto at = std::find(slots.begin(), slots.end(), id);
    return at == slots.end() ? -1 : static_cast<int>(at - slots.begin());
  }
  int index(int id) const {
    return property(id, "prefix").truthy() ? -1 : slot(property(id, "__sootsimAnimatedSlot").number);
  }
  bool collect(int id, Numbers& output) const;
  bool slotted(int id, Numbers& output) const;
  Glass glass(int id, const Indexes& parameters, bool material) const;
  bool nested(int id, const std::string& prefix, Indexes& indexes) const;
};

inline bool Compiler::collect(int id, Numbers& output) const {
  const Value& node = value(id);
  const auto append = [&](int item) {
    if (value(item).kind != 2) return false;
    const double number = value(item).number;
    if (std::find(output.begin(), output.end(), number) == output.end()) output.push_back(number);
    return true;
  };
  if (marker(id)) return append(node.get("__sootsimAnimatedSlot"));
  const Value& stringSlots = property(id, "__sootsimAnimatedSlots");
  if (node.object() && stringSlots.kind == 6) {
    for (int item : stringSlots.elements) if (!append(item)) return false;
    return true;
  }
  const Value& drive = property(id, "__sootsimAnimatedDrive");
  if (node.object() && drive.kind == 6) {
    for (int item : drive.elements)
      if (!value(item).has("constant") && !append(value(item).get("slot"))) return false;
    return true;
  }
  if (node.kind == 6) {
    for (int item : node.elements) if (!collect(item, output)) return false;
  } else if (node.kind == 5) {
    for (const auto& member : node.members)
      if (member.enumerable && !collect(member.value, output)) return false;
  }
  return true;
}

inline bool Compiler::slotted(int id, Numbers& output) const {
  Numbers found;
  if (!collect(id, found)) return false;
  for (double number : found) {
    const int at = slot(number);
    if (at < 0) return false;
    output.push_back(at);
  }
  return true;
}

inline Glass Compiler::glass(int id, const Indexes& parameters, bool material) const {
  Glass out;
  if (value(id).kind != 5) return out;
  const auto plain = [&](int leaf) {
    return marker(leaf) && !property(leaf,"prefix").truthy() &&
        !property(leaf,"suffix").truthy() && !property(leaf,"unit").truthy();
  };
  const auto take = [&](int leaf, double code, const Strings& paths) {
    if (code < 0 || !plain(leaf)) return slotted(leaf, out.objectIndexes);
    const int at = slot(property(leaf,"__sootsimAnimatedSlot").number);
    if (at < 0) return false;
    out.pairs.insert(out.pairs.end(), {code, double(at)});
    for (const auto& path : paths) set(out.indexes, path, at);
    return true;
  };
  const auto rest = [&](int leaf, const Strings& omitted) {
    for (const auto& field : value(leaf).members)
      if (field.enumerable && !includes(omitted, field.key) &&
          !slotted(field.value, out.objectIndexes)) return false;
    return true;
  };
  const bool refracts = material && property(id,"material").kind == 0;
  const Indexes refraction = {{"thickness",14},{"lightIntensity",15},{"ambientStrength",16},
      {"edgeAmbient",17},{"chromaticAberration",18}};
  const Indexes rim = {{"ambient",21},{"key",22},{"kick",23}};
  for (const auto& member : value(id).members) {
    if (!member.enumerable) continue;
    const auto& key = member.key;
    const int leaf = member.value;
    if (material && includes(folded,key)) {
      if (!slotted(leaf,out.objectIndexes)) return {};
    } else if (material && key == "adaptiveForeground" && value(leaf).kind == 5) {
      for (const auto& foreground : value(leaf).members) {
        if (!foreground.enumerable) continue;
        if (value(foreground.value).kind != 5) {
          if (!slotted(foreground.value,out.objectIndexes)) return {};
          continue;
        }
        const int code = foreground.key == "lightMaterial" ? 10 : foreground.key == "darkMaterial" ? 11 : -1;
        if (!take(value(foreground.value).get("baseLevel"),code,
              {"adaptiveForeground." + foreground.key + ".baseLevel"}) ||
            !rest(foreground.value,{"baseLevel"})) return {};
      }
    } else if (material && key == "interactionGlow" && value(leaf).kind == 5) {
      if (!take(value(leaf).get("opacity"),13,{"interactionGlow.opacity"}) ||
          !rest(leaf,{"opacity"})) return {};
    } else if (refracts && key == "rimFold" && value(leaf).kind == 6) {
      for (size_t n = 0; n < value(leaf).elements.size(); ++n)
        if (!take(value(leaf).elements[n],n == 1 ? 19 : n == 2 ? 20 : -1,
              {"rimFold." + std::to_string(n)})) return {};
    } else if (refracts && key == "rimLighting" && value(leaf).kind == 5 &&
               property(leaf,"light").kind == 5 && property(leaf,"dark").kind == 5) {
      const int light = value(leaf).get("light"), dark = value(leaf).get("dark");
      Strings names;
      for (int scheme : {light,dark}) for (const auto& field : value(scheme).members)
        if (field.enumerable) add(names,field.key);
      for (const auto& name : names) {
        const int l = value(light).get(name), d = value(dark).get(name);
        const bool shared = plain(l) && plain(d) &&
            property(l,"__sootsimAnimatedSlot").number == property(d,"__sootsimAnimatedSlot").number;
        if (shared ? !take(l,get(rim,name),{"rimLighting.light." + name,"rimLighting.dark." + name})
                   : !slotted(l,out.objectIndexes) || !slotted(d,out.objectIndexes)) return {};
      }
      if (!rest(leaf,{"light","dark"})) return {};
    } else if (refracts && key == "contour" && value(leaf).kind == 6) {
      for (size_t n = 0; n < value(leaf).elements.size(); ++n) {
        const int shadow = value(leaf).elements[n];
        if (n >= 2 || value(shadow).kind != 5) {
          if (!slotted(shadow,out.objectIndexes)) return {};
          continue;
        }
        const int opacity = value(shadow).get("opacity"), dark = value(shadow).get("opacityDark");
        const int effectiveDark = value(dark).kind <= 1 ? opacity : dark;
        const std::string path = "contour." + std::to_string(n);
        if (!take(opacity,24 + 2 * n,{path + ".opacity"}) ||
            !take(effectiveDark,25 + 2 * n,value(dark).kind == 0 ? Strings{} : Strings{path + ".opacityDark"}) ||
            !rest(shadow,{"opacity","opacityDark"})) return {};
      }
    } else {
      const bool overridden = (key == "cornerRadius" && property(id,"cornerRadii").kind > 1) ||
          (key == "vibrancy" && property(id,"vibrancyDark").kind > 1);
      const double code = get(parameters,key,refracts ? get(refraction,key) : -1);
      if (!take(leaf,overridden ? -1 : code,{key})) return {};
    }
  }
  out.valid = !out.pairs.empty();
  return out;
}

inline bool Compiler::nested(int id, const std::string& prefix, Indexes& indexes) const {
  for (const auto& member : value(id).members) {
    if (!member.enumerable) continue;
    const std::string path = prefix.empty() ? member.key : prefix + "." + member.key;
    if (marker(member.value)) {
      if (property(member.value,"prefix").truthy() || property(member.value,"suffix").truthy() ||
          property(member.value,"unit").truthy()) return false;
      const int at = slot(property(member.value,"__sootsimAnimatedSlot").number);
      if (at < 0) return false;
      set(indexes, path, at);
    } else if (value(member.value).object()) {
      if (value(member.value).kind == 6 || !nested(member.value, path, indexes)) return false;
    }
  }
  return true;
}

}  // namespace peach_scene_program
#endif
