#ifndef PEACH_PAINT_VALUES_H_
#define PEACH_PAINT_VALUES_H_

#include "../core/style/style_fields.h"
#include "../core/utf.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace peach_paint {

#if defined(__GNUC__) || defined(__clang__)
#define PEACH_PAINT_FIELD_INLINE __attribute__((always_inline)) inline
#else
#define PEACH_PAINT_FIELD_INLINE inline
#endif

PEACH_PAINT_FIELD_INLINE constexpr uint32_t paintField(const char* key) {
    uint32_t hash = 2166136261;
    while (*key) hash = (hash ^ static_cast<uint8_t>(*key++)) * 16777619;
    return hash;
}

PEACH_PAINT_FIELD_INLINE constexpr uint32_t paintField(const char* key, size_t length) {
    uint32_t hash = 2166136261;
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ static_cast<uint8_t>(key[i])) * 16777619;
    return hash;
}

constexpr uint32_t kGlassHostLeaf = paintField("__peachGlassHostLeaf");

extern std::vector<std::string> paintStrings;
extern std::unordered_map<std::string, uint32_t> paintNames;

inline uint32_t fieldForPaintName(uint32_t name) {
    static std::vector<uint32_t> fields{0};
    if (name >= fields.size()) fields.resize(size_t(name) + 1);
    auto& field = fields[name];
    if (!field) field = peach_style_store::field(peach::utf16(paintStrings[name]));
    return field;
}

struct PaintFieldRef { uint32_t name, id; };

inline PaintFieldRef readPaintField(const double*& input) {
    const double name = *input++;
    if (name < 0) return {uint32_t(-name), uint32_t(*input++)};
    return {uint32_t(name), fieldForPaintName(uint32_t(name))};
}

enum PaintValueKind {
    kUndefined, kNull, kNumber, kString, kBoolean, kObject, kArray, kOpaqueArray,
    kBoundScalar, kPaintFunction, kPaintLive, kPaintRecord, kPaintOrderedRecord, kInternedPaintObject
};

double paintBoundScalar(int slot, int program, int index, int lane);

struct PaintValue {
    int kind = kUndefined;
    double number = 0;
    int slot = -1, program = -1, index = -1, lane = -1;
    std::string text;
    std::unordered_map<uint32_t, PaintValue> members;
    std::vector<PaintValue> elements;
    bool projected = false;
    uint32_t internId = 0;

    static PaintValue object() { return {.kind = kObject}; }
    static PaintValue array() { return {.kind = kArray}; }
    static PaintValue numeric(double value) { return {.kind = kNumber, .number = value}; }
    static PaintValue boolean(bool value) { return {.kind = kBoolean, .number = double(value)}; }
    bool isNull() const { return kind == kNull; }
    bool isString() const { return kind == kString; }
    bool isNumber() const { return kind == kNumber; }
    bool truthy() const {
        if (kind == kNumber || kind == kBoolean) return number != 0 && !std::isnan(number);
        if (kind == kString) return !text.empty();
        return kind == kObject || kind == kArray || kind == kOpaqueArray || kind == kBoundScalar;
    }
    bool defined() const { return kind != kUndefined; }
    const PaintValue& get(uint32_t field) const {
        static const PaintValue empty;
        if (members.empty()) return empty;
        const auto found = members.find(field);
        return found == members.end() ? empty : found->second;
    }
    PEACH_PAINT_FIELD_INLINE const PaintValue& get(const char* name) const {
        return get(paintField(name));
    }
    void set(uint32_t field, PaintValue value) {
        members.insert_or_assign(field, std::move(value));
    }
    PEACH_PAINT_FIELD_INLINE void set(const char* name, PaintValue value) {
        set(paintField(name), std::move(value));
    }
    const PaintValue& operator[](size_t index) const {
        static const PaintValue empty;
        return index < elements.size() ? elements[index] : empty;
    }
    double floatValue() const {
        if (kind == kBoundScalar) return projected ? number : paintBoundScalar(slot,program,index,lane);
        if (kind == kNumber) return number;
        if (kind != kString) return NAN;
        const char* start = text.c_str();
        while (*start && std::isspace(static_cast<unsigned char>(*start))) ++start;
        const char* digits = start;
        if (*digits == '+' || *digits == '-') ++digits;
        if (digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) return *start == '-' ? -0.0 : 0;
        if ((*digits == 'i' || *digits == 'I') && std::string(digits).rfind("Infinity",0) != 0) return NAN;
        char* end;
        const double result = std::strtod(start, &end);
        return end == start ? NAN : result;
    }
    double numericValue() const {
        if (kind == kBoundScalar) return text.empty() ? (projected ? number : paintBoundScalar(slot,program,index,lane)) : NAN;
        if (kind == kNull) return 0;
        if (kind == kNumber || kind == kBoolean) return number;
        if (kind != kString) return NAN;
        const char* start = text.c_str();
        while (*start && std::isspace(static_cast<unsigned char>(*start))) ++start;
        if (!*start) return 0;
        char* end;
        const double result = std::strtod(start, &end);
        while (*end && std::isspace(static_cast<unsigned char>(*end))) ++end;
        return end == start || *end ? NAN : result;
    }
};

inline const PaintValue& dynamicColorVariant(const PaintValue& variants, bool dark, bool contrast) {
    if (contrast) {
        const auto& high = variants.get(dark ? "highContrastDark" : "highContrastLight");
        if (high.defined()) return high;
    }
    const auto& chosen = variants.get(dark ? "dark" : "light");
    if (chosen.defined() && !chosen.isNull()) return chosen;
    const auto& light = variants.get("light");
    return light.defined() && !light.isNull() ? light : variants.get("dark");
}

inline PaintValue readPaintValue(const double*& input, int slot = -1, const char16_t* text = nullptr) {
    PaintValue value;
    value.kind = *input++;
    value.slot = slot;
    if (value.kind == kBoundScalar) {
        value.program = *input++; value.index = *input++; value.lane = *input++;
        value.text = paintStrings[static_cast<size_t>(*input++)];
        return value;
    }
    if (value.kind == kNumber || value.kind == kBoolean || value.kind == kOpaqueArray)
        value.number = *input++;
    else if (value.kind == kString) {
        const size_t offset = *input++;
        if (text) {
            const size_t length = *input++;
            value.text = peach::utf8(std::u16string_view(text + offset, length));
        } else value.text = paintStrings[offset];
    }
    else if (value.kind == kObject || value.kind == kPaintRecord ||
             value.kind == kPaintOrderedRecord || value.kind == kInternedPaintObject) {
        const bool interned = value.kind != kObject && !(value.kind == kPaintOrderedRecord && text);
        const bool retainNames = value.kind == kPaintRecord;
        const bool retainFields = value.kind == kPaintOrderedRecord;
        value.kind = kObject;
        const int count = *input++;
        if (retainFields) value.elements.reserve(count);
        for (int i = 0; i < count; ++i) {
            const auto [nameId, field] = interned ? readPaintField(input)
                                                  : PaintFieldRef{0, uint32_t(*input++)};
            if (retainNames) {
                PaintValue name;
                name.kind = kString;
                name.text = paintStrings[nameId];
                value.elements.push_back(std::move(name));
            } else if (retainFields) {
                value.elements.push_back({.kind = kNumber, .number = double(field)});
            }
            value.members.emplace(field, readPaintValue(input, slot, text));
        }
    } else if (value.kind == kPaintLive) {
        value.elements.push_back(readPaintValue(input, slot, text));
    } else if (value.kind == kArray) {
        const int count = *input++;
        value.elements.reserve(count);
        for (int i = 0; i < count; ++i) value.elements.push_back(readPaintValue(input, slot, text));
    }
    return value;
}

struct RootGlassCover {
    int topChild = -1;
    int portalIndex = -1;
    double from = 0;
    double to = 0;
    double start = 0;
};
struct RootGlassCoverCache {
    uint64_t coverGen = 0;
    uint64_t parentGen = 0;
    uint64_t portalRev = 0;
    std::vector<RootGlassCover> covers;
};
extern std::vector<std::shared_ptr<PaintValue>> paintProps;
extern std::unordered_map<uint64_t, PaintValue> pendingNodePaint;
extern std::vector<int> glassCoverSlots;
extern std::vector<uint8_t> glassCoverPresent;
extern uint64_t glassCoverGeneration;
extern std::unordered_map<int, RootGlassCoverCache> rootGlassCovers;
inline bool validGlassCoverValue(const PaintValue& value) {
    return value.kind == kObject && value.get("from").kind == kNumber &&
           value.get("to").kind == kNumber && value.get("start").kind == kNumber;
}
inline void untrackGlassCoverSlot(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= glassCoverPresent.size() || !glassCoverPresent[slot]) return;
    glassCoverPresent[slot] = 0;
    auto it = std::find(glassCoverSlots.begin(), glassCoverSlots.end(), slot);
    if (it != glassCoverSlots.end()) {
        *it = glassCoverSlots.back();
        glassCoverSlots.pop_back();
        ++glassCoverGeneration;
        if (glassCoverSlots.empty()) rootGlassCovers.clear();
    }
}
inline void markGlassCoverSlot(int slot) {
    if (slot < 0) return;
    if (static_cast<size_t>(slot) >= glassCoverPresent.size())
        glassCoverPresent.resize(static_cast<size_t>(slot) + 1, 0);
    if (!glassCoverPresent[slot]) {
        glassCoverPresent[slot] = 1;
        glassCoverSlots.push_back(slot);
    }
    ++glassCoverGeneration;
}
inline void trackGlassCoverSlot(int slot, const PaintValue& props) {
    if (validGlassCoverValue(props.get("__peachCoversGlass"))) {
        markGlassCoverSlot(slot);
    } else {
        untrackGlassCoverSlot(slot);
    }
}
inline std::vector<int> textInputSlots;
inline std::vector<uint8_t> textInputPresent;
inline void untrackTextInputSlot(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= textInputPresent.size() || !textInputPresent[slot]) return;
    textInputPresent[slot] = 0;
    auto it = std::find(textInputSlots.begin(), textInputSlots.end(), slot);
    if (it != textInputSlots.end()) {
        *it = textInputSlots.back();
        textInputSlots.pop_back();
    }
}
inline void trackTextInputSlot(int slot, bool active) {
    if (slot < 0) return;
    if (active) {
        if (static_cast<size_t>(slot) >= textInputPresent.size())
            textInputPresent.resize(static_cast<size_t>(slot) + 1, 0);
        if (!textInputPresent[slot]) {
            textInputPresent[slot] = 1;
            textInputSlots.push_back(slot);
        }
    } else {
        untrackTextInputSlot(slot);
    }
}
inline PaintValue& ensurePaintProps(int slot) {
    if (static_cast<size_t>(slot) >= paintProps.size())
        paintProps.resize(static_cast<size_t>(slot) + 1);
    auto& props = paintProps[slot];
    if (!props) props = std::make_shared<PaintValue>();
    else if (props.use_count() > 1) props = std::make_shared<PaintValue>(*props);
    props->internId = 0;
    return *props;
}
inline void setSharedPaintProps(int slot, const std::shared_ptr<PaintValue>& shared) {
    if (!shared) {
        if (slot >= 0 && static_cast<size_t>(slot) < paintProps.size())
            paintProps[slot].reset();
        return;
    }
    if (static_cast<size_t>(slot) >= paintProps.size())
        paintProps.resize(static_cast<size_t>(slot) + 1);
    paintProps[slot] = shared;
}
inline const PaintValue* findPaintPropsConst(int slot) {
    return slot >= 0 && static_cast<size_t>(slot) < paintProps.size()
               ? paintProps[slot].get()
               : nullptr;
}
inline PaintValue* findPaintProps(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= paintProps.size()) return nullptr;
    auto& props = paintProps[slot];
    if (!props) return nullptr;
    if (props.use_count() > 1) props = std::make_shared<PaintValue>(*props);
    props->internId = 0;
    return props.get();
}
inline uint32_t nextPaintPropsInternId() {
    static uint32_t next = 1;
    uint32_t id = next++;
    if (id == 0 || id == 0xFFFFFFFFu) {
        next = 1;
        id = next++;
    }
    return id;
}
inline bool isStaticInternablePaintValue(const PaintValue& value, int depth = 0) {
    if (depth > 4) return false;
    switch (value.kind) {
        case kUndefined:
        case kNull:
        case kNumber:
        case kBoolean:
            return true;
        case kString:
            return value.text.size() <= 256;
        case kObject:
            if (value.members.size() > 12 || !value.elements.empty()) return false;
            for (const auto& [field, member] : value.members) {
                if (field == kGlassHostLeaf || field == paintField("__peachCoversGlass"))
                    return false;
                if (!isStaticInternablePaintValue(member, depth + 1)) return false;
            }
            return true;
        case kArray:
            if (value.elements.size() > 16) return false;
            for (const auto& element : value.elements) {
                if (!isStaticInternablePaintValue(element, depth + 1)) return false;
            }
            return true;
        default:
            return false;
    }
}
inline uint64_t hashStaticPaintPropValue(const PaintValue& value) {
    uint64_t h = (uint64_t(value.kind) + 1) * 0x9e3779b97f4a7c15ull;
    const auto mix = [&](uint64_t w) {
        h = (h ^ w) * 0xff51afd7ed558ccdull;
        h ^= h >> 32;
    };
    if (value.kind == kNumber || value.kind == kBoolean) {
        const double d = std::isnan(value.number) ? std::numeric_limits<double>::quiet_NaN()
                                                  : value.number;
        uint64_t bits;
        std::memcpy(&bits, &d, sizeof bits);
        mix(bits);
    } else if (value.kind == kString) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(value.text.data());
        size_t len = value.text.size();
        mix(len);
        for (; len >= 8; bytes += 8, len -= 8) {
            uint64_t w;
            std::memcpy(&w, bytes, 8);
            mix(w);
        }
        if (len) {
            uint64_t tail = 0;
            std::memcpy(&tail, bytes, len);
            mix(tail);
        }
    } else if (value.kind == kObject) {
        uint64_t sum = 0;
        for (const auto& [field, member] : value.members) {
            uint64_t mh = (uint64_t(field) * 0x9e3779b97f4a7c15ull) ^ hashStaticPaintPropValue(member);
            mh = (mh ^ (mh >> 30)) * 0xbf58476d1ce4e5b9ull;
            sum += mh;
        }
        mix(value.members.size());
        mix(sum);
    } else if (value.kind == kArray) {
        mix(value.elements.size());
        for (const auto& element : value.elements) mix(hashStaticPaintPropValue(element));
    }
    return h;
}
inline bool sameStaticPaintPropValue(const PaintValue& a, const PaintValue& b) {
    if (a.kind != b.kind) return false;
    if (a.kind == kNumber || a.kind == kBoolean) {
        if (std::isnan(a.number) && std::isnan(b.number)) return true;
        uint64_t ab, bb;
        std::memcpy(&ab, &a.number, sizeof ab);
        std::memcpy(&bb, &b.number, sizeof bb);
        return ab == bb;
    }
    if (a.kind == kString) return a.text == b.text;
    if (a.kind == kArray) {
        if (a.elements.size() != b.elements.size()) return false;
        for (size_t i = 0; i < a.elements.size(); ++i)
            if (!sameStaticPaintPropValue(a.elements[i], b.elements[i])) return false;
        return true;
    }
    if (a.kind == kObject) {
        if (a.members.size() != b.members.size()) return false;
        for (const auto& [field, member] : a.members) {
            const auto found = b.members.find(field);
            if (found == b.members.end() || !sameStaticPaintPropValue(member, found->second))
                return false;
        }
        return true;
    }
    return true;
}
inline std::shared_ptr<PaintValue> internStaticPaintProps(PaintValue& candidate) {
    if (!isStaticInternablePaintValue(candidate)) return {};
    const uint64_t h = hashStaticPaintPropValue(candidate);
    struct StaticEntry {
        uint64_t hash = 0;
        std::shared_ptr<PaintValue> value;
    };
    static constexpr size_t kSets = 256, kWays = 4;
    static std::array<StaticEntry, kSets * kWays> cache{};
    static std::array<uint8_t, kSets> cursor{};
    const size_t set = h & (kSets - 1);
    const size_t base = set * kWays;
    size_t emptyWay = kWays;
    for (size_t w = 0; w < kWays; ++w) {
        auto& entry = cache[base + w];
        if (!entry.value) {
            if (emptyWay == kWays) emptyWay = w;
            continue;
        }
        if (entry.hash == h && sameStaticPaintPropValue(*entry.value, candidate))
            return entry.value;
    }
    candidate.slot = -1;
    candidate.internId = nextPaintPropsInternId();
    auto shared = std::make_shared<PaintValue>(std::move(candidate));
    const size_t way = emptyWay < kWays ? emptyWay : (cursor[set]++ & (kWays - 1));
    cache[base + way] = {h, shared};
    return shared;
}
inline void erasePaintProps(int slot) {
    if (slot >= 0 && static_cast<size_t>(slot) < paintProps.size())
        paintProps[slot].reset();
}
inline const PaintValue& nodeProps(int slot) {
    static const PaintValue empty;
    const auto* found = findPaintPropsConst(slot);
    return found ? *found : empty;
}

}  // namespace peach_paint

#endif
