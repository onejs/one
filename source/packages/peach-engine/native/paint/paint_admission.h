#ifndef PEACH_PAINT_ADMISSION_H_
#define PEACH_PAINT_ADMISSION_H_

#include "classify_policy.h"
#include <algorithm>
#include <cstring>

namespace peach_paint {

struct PaintInputBuffer {
    std::vector<uint64_t> words;
    std::string text;
    void clear() { words.clear(); text.clear(); }
    bool operator==(const PaintInputBuffer& other) const {
        return words == other.words && text == other.text;
    }
};
struct PaintInputHeader {
    uint32_t kind = 0, flags = 0, unownedLive = 0, personality = 0;
    uint64_t widthBits = 0, heightBits = 0;
    int children = 0;
    bool visibleAnim = false, hostReason = false, clips = false;
    bool operator==(const PaintInputHeader&) const = default;
};

struct PaintAdmission {
    int tag = -1;
    uint64_t styleRevision = UINT64_MAX;
    bool transformBoxValid = false;
    bool hasInputs = false;
    PaintInputHeader header;
    PaintInputBuffer inputs;
};
inline std::vector<PaintAdmission> paintAdmissions;
inline PaintInputBuffer paintAdmissionScratch;
inline std::vector<uint32_t> paintAdmissionNames;

inline uint64_t paintNumberBits(double value) {
    uint64_t bits;
    if (std::isnan(value)) bits = UINT64_C(0x7ff8000000000000);
    else std::memcpy(&bits,&value,sizeof(bits));
    return bits;
}

inline void dropPaintAdmission(int slot) {
    if (slot >= 0 && static_cast<size_t>(slot) < paintAdmissions.size()) {
        auto& entry = paintAdmissions[slot];
        if (entry.tag < 0) return;
        entry.tag = -1;
        entry.styleRevision = UINT64_MAX;
        if (entry.hasInputs) {
            entry.hasInputs = false;
            entry.inputs.clear();
        }
    }
}

inline void paintInputNumber(PaintInputBuffer& into, double value) {
    into.words.push_back(kNumber);
    into.words.push_back(paintNumberBits(value));
}
inline void paintInputWord(PaintInputBuffer& into, uint64_t value) {
    into.words.push_back(100);
    into.words.push_back(value);
}

inline bool paintInputValue(PaintInputBuffer& into, const PaintValue& value) {
    if (value.kind == kNumber) { paintInputNumber(into,value.number); return true; }
    if (value.kind == kOpaqueArray) return false;
    into.words.push_back(static_cast<uint64_t>(value.kind));
    into.words.push_back(value.kind == kBoolean ? static_cast<uint64_t>(value.number) : 0);
    into.words.push_back(value.text.size());
    if (!value.text.empty()) into.text.append(value.text);
    if (value.kind == kArray) {
        paintInputWord(into,value.elements.size());
        for (const auto& child : value.elements) if (!paintInputValue(into,child)) return false;
    } else if (value.kind == kObject) {
        const size_t base = paintAdmissionNames.size();
        paintAdmissionNames.reserve(base + value.members.size());
        for (const auto& entry : value.members) paintAdmissionNames.push_back(entry.first);
        std::sort(paintAdmissionNames.begin() + base,paintAdmissionNames.end());
        const size_t count = paintAdmissionNames.size() - base;
        paintInputWord(into,count);
        for (size_t i = 0; i < count; ++i) {
            const uint32_t name = paintAdmissionNames[base + i];
            paintInputWord(into,name);
            if (!paintInputValue(into,value.get(name))) {
                paintAdmissionNames.resize(base);
                return false;
            }
        }
        paintAdmissionNames.resize(base);
    }
    return true;
}

bool paintAdmissionClips(int slot);

inline PaintInputHeader readPaintInputHeader(int slot, const PaintNodeFacts& node,
                                             const PaintStyleFacts& style, double w, double h,
                                             int8_t knownLayerHost = -1, int8_t knownClips = -1) {
    using namespace peach_scene;
    int children = 0;
    for (int child = policyInteger(slot,kFirstChild); child >= 0; child = policyInteger(child,kNextSibling)) ++children;
    return {
        node.kind,
        node.flags,
        style.flags & kUnownedLiveStyle,
        policyContext.personality,
        paintNumberBits(w),
        paintNumberBits(h),
        children,
        paintVisibleAnimation(slot) || paintOpacityDynamic(slot, style),
        knownLayerHost >= 0 ? knownLayerHost != 0 : policyLayerHostReason(slot) != 0,
        knownClips >= 0 ? knownClips != 0 : paintAdmissionClips(slot),
    };
}

inline bool collectPaintInputs(int slot, PaintInputBuffer& into, PaintInputHeader* outHeader = nullptr) {
    using namespace peach_scene;
    constexpr uint32_t kFPortalHidden = paintField("_portalSourceHidden");
    constexpr uint32_t kFDrivenKeys = paintField("___sootsimAnimatedDrivenKeys");
    constexpr uint32_t kFDrivenNames = paintField("___sootsimAnimatedDrivenKeyNames");
    constexpr uint32_t kFDrivenLease = paintField("___sootsimAnimatedDrivenLeaseState");
    constexpr uint32_t kFTransform = paintField("transform");
    constexpr uint32_t kFOpacity = paintField("opacity");
    into.clear();
    const auto& node = nodeFacts(slot);
    const auto& style = styleFacts(slot);
    const double w = policyNumber(slot,kWidth), h = policyNumber(slot,kHeight);
    const PaintInputHeader hdr = readPaintInputHeader(slot,node,style,w,h);
    if (outHeader) *outHeader = hdr;
    paintInputWord(into,hdr.kind);
    paintInputWord(into,hdr.flags);
    static const PaintValue emptyValue;
    const auto* portalHidden = (style.policyBits & kPolicyPortalSourceHidden) ? style.key(kFPortalHidden) : nullptr;
    if (!paintInputValue(into,portalHidden ? portalHidden->value : emptyValue)) return false;
    into.words.push_back(kNumber); into.words.push_back(hdr.widthBits);
    into.words.push_back(kNumber); into.words.push_back(hdr.heightBits);
    paintInputWord(into,hdr.children);
    paintInputWord(into,hdr.unownedLive);
    paintInputWord(into,hdr.visibleAnim);
    paintInputWord(into,hdr.hostReason);
    paintInputWord(into,hdr.clips);
    paintInputWord(into,hdr.personality);
    const bool transformBox = w >= 1 && h >= 1;
    for (const auto& key : style.keys) {
        if (!(key.flags & kKeyPresent)) continue;
        if (key.field == kFDrivenKeys || key.field == kFDrivenNames || key.field == kFDrivenLease) continue;
        if (key.flags & kKeyAccessor) return false;
        paintInputWord(into,key.field);
        if (key.field != kFTransform && key.owned()) paintInputWord(into,1);
        else if (key.field == kFOpacity && key.value.kind == kNumber) {
            const double value = key.value.number;
            paintInputNumber(into,value <= 0 ? value : value < 1 ? 0.5 : value == 1 ? 1 : 2);
        } else if (key.field == kFTransform && transformBox &&
                   (key.value.kind == kArray || key.value.kind == kOpaqueArray) &&
                   (style.policyBits & kPolicyTransformNonEmpty) && (key.owned() || (key.flags & kKeyAdmissionTransform))) paintInputWord(into,2);
        else if (!(key.flags & kKeySnapshot)) return false;
        else if (!paintInputValue(into,key.value)) return false;
    }
    return true;
}

inline bool paintAdmissionMatches(int slot) {
    using namespace peach_scene;
    if (slot < 0 || static_cast<size_t>(slot) >= paintAdmissions.size()) return false;
    const auto& entry = paintAdmissions[slot];
    if (entry.tag < 0 || entry.tag != policyInteger(slot,kTag)) return false;
    const auto& style = styleFacts(slot);
    const double w = policyNumber(slot,kWidth), h = policyNumber(slot,kHeight);
    if (entry.styleRevision == style.revision && entry.transformBoxValid == (w >= 1 && h >= 1)) {
        const auto& node = nodeFacts(slot);
        return entry.header == readPaintInputHeader(slot,node,style,w,h);
    }
    return entry.hasInputs && collectPaintInputs(slot,paintAdmissionScratch) && entry.inputs == paintAdmissionScratch;
}

inline bool stampPaintAdmission(int slot, int8_t knownLayerHost = -1, int8_t knownClips = -1) {
    using namespace peach_scene;
    const int kind = policyInteger(slot,kPaintKind);
    const auto& node = nodeFacts(slot);
    if (node.kind != kKindViewField || (kind != kKindBox && kind != kKindHost && kind != kKindSkip)) {
        dropPaintAdmission(slot);
        return false;
    }
    if (!node.clientInputs) {
        const auto& style = styleFacts(slot);
        const double w = policyNumber(slot,kWidth), h = policyNumber(slot,kHeight);
        if (static_cast<size_t>(slot) >= paintAdmissions.size())
            paintAdmissions.resize(static_cast<size_t>(slot) + 1);
        auto& entry = paintAdmissions[slot];
        entry.tag = policyInteger(slot,kTag);
        entry.styleRevision = style.revision;
        entry.transformBoxValid = w >= 1 && h >= 1;
        entry.hasInputs = false;
        entry.header = readPaintInputHeader(slot,node,style,w,h,knownLayerHost,knownClips);
        entry.inputs.clear();
        return true;
    }
    PaintInputHeader header;
    if (!collectPaintInputs(slot,paintAdmissionScratch,&header)) { dropPaintAdmission(slot); return false; }
    if (static_cast<size_t>(slot) >= paintAdmissions.size())
        paintAdmissions.resize(static_cast<size_t>(slot) + 1);
    const double w = policyNumber(slot,kWidth), h = policyNumber(slot,kHeight);
    auto& entry = paintAdmissions[slot];
    entry.tag = policyInteger(slot,kTag);
    entry.styleRevision = styleFacts(slot).revision;
    entry.transformBoxValid = w >= 1 && h >= 1;
    entry.hasInputs = true;
    entry.header = header;
    entry.inputs = paintAdmissionScratch;
    return true;
}

}
#endif
