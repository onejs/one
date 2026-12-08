#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace peach_measure {

// indices match engine/frame-breakdown.ts; these measure elapsed calls, not gpu execution.
enum Work { kLayout = 7, kPaint = 8, kRecord = 9, kSubmit = 10, kPipeline = 12, kRaster = 13,
            kGlyph = 14, kMask = 15 };

// answered by the host (frame-breakdown.cpp; src/engine/frame-breakdown.ts): begin returns the
// start time or -1 when no capture runs
void submitted();
double begin();
void end(int work, double start, const char* key);

class Scope {
public:
    explicit Scope(Work work) : work_(work) {
        start_ = begin();
    }
    ~Scope() {
        if (start_ >= 0) end(static_cast<int>(work_), start_, key_.c_str());
    }
    bool active() const { return start_ >= 0; }
    // retain the complete key bytes, not a hash that could conflate distinct misses.
    void key(const char* tag, const void* bytes, size_t length) {
        if (!active()) return;
        key_ += tag;
        key_ += ':';
        const auto* data = static_cast<const uint8_t*>(bytes);
        static constexpr char hex[] = "0123456789abcdef";
        for (size_t i = 0; i < length; ++i) {
            key_ += hex[data[i] >> 4];
            key_ += hex[data[i] & 15];
        }
        key_ += ';';
    }
    template <typename Key> void uniqueKey(const Key& key) {
        if (!active()) return;
        const auto domain = key.domain();
        this->key("domain", &domain, sizeof(domain));
        this->key(key.tag() ? key.tag() : "key", key.data(), key.dataSize());
    }
private:
    Work work_;
    double start_ = -1;
    std::string key_;
};
}
