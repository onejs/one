#ifndef PEACH_PAINT_GLASS_MOTION_H_
#define PEACH_PAINT_GLASS_MOTION_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace peach_uikit_glass {

// only geometry history survives a frame. every backdrop is captured anew.
class GlassMotion {
public:
    void configure(size_t capacity) { capacity_ = capacity; }
    void clear() { records_.clear(); }
    void dispose(uintptr_t parent) {
        for (auto it = records_.begin(); it != records_.end();) {
            if (it->second.parent == parent) it = records_.erase(it);
            else ++it;
        }
    }

    double sample(int slot, double id, uintptr_t parent, double now,
                  const std::array<double, 8>& corners, double threshold,
                  double holdMs, double divisor) {
        auto found = records_.find(slot);
        if (found != records_.end() && (found->second.id != id ||
                found->second.parent != parent || now < found->second.time)) {
            records_.erase(found);
            found = records_.end();
        }
        if (found == records_.end()) {
            if (records_.size() >= capacity_) {
                const auto oldest = std::min_element(records_.begin(), records_.end(),
                        [](const auto& a, const auto& b) { return a.second.time < b.second.time; });
                records_.erase(oldest);
            }
            records_.emplace(slot, Record{id, parent, now, now, now, corners});
            return 1;
        }
        Record& record = found->second;
        const double elapsed = now - record.time;
        if (elapsed > 0) {
            double distance = 0;
            for (int i = 0; i < 8; i += 2) {
                distance = std::max(distance, std::hypot(corners[i] - record.corners[i],
                                                        corners[i + 1] - record.corners[i + 1]));
            }
            const double speed = distance * 1000 / elapsed;
            if (speed > threshold) record.fastUntil = now + holdMs;
            else if (speed > 12.0 && divisor > 2.0) record.slowUntil = now + holdMs;
            record.time = now;
            record.corners = corners;
        }
        if (now < record.fastUntil) return divisor;
        if (now < record.slowUntil) return std::min(divisor, 2.0);
        return 1;
    }

private:
    struct Record {
        double id;
        uintptr_t parent;
        double time;
        double fastUntil;
        double slowUntil;
        std::array<double, 8> corners;
    };
    size_t capacity_ = 0;
    std::unordered_map<int, Record> records_;
};

}  // namespace peach_uikit_glass

#endif  // PEACH_PAINT_GLASS_MOTION_H_
