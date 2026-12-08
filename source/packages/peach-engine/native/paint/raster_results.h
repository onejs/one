#ifndef PEACH_PAINT_RASTER_RESULTS_H_
#define PEACH_PAINT_RASTER_RESULTS_H_

#if !defined(SK_GRAPHITE)
#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "src/core/SkBitmapDevice.h"
#include "src/core/SkCanvasPriv.h"
#include "src/core/SkMask.h"

namespace peach_uikit_glass {

// raster reuse compares sampled images, destination pixels, clip coverage
// and the draw state. entries retain no surface or image references and
// survive temporary surface disposal until context clear or bounded eviction.
// root writes use the canvas so snapshots retain their copy-on-write contract.
// layer writes stay on their device until the canvas composites the layer.
// shader clips always execute a fresh draw.
class RasterResults {
public:
    struct Pending {
        std::vector<unsigned char> key;
        std::vector<unsigned char> before;
        std::vector<unsigned char> coverage;
        SkIRect bounds;
        SkImageInfo info;
        double id = 0;
    };
    enum class Match { fresh, miss, hit };
    void configure(size_t capacity, size_t bytes) {
        capacity_ = std::min(capacity, size_t{256});
        budget_ = std::min(bytes, size_t{32 * 1024 * 1024});
        trim(0, 0);
    }
    void clear() {
        entries_.clear();
        bytes_ = 0;
    }
    struct Parameters {
        const void* data;
        size_t bytes;
    };
    Match begin(SkCanvas* canvas, SkSurface* parent, const SkRect& rect,
                std::initializer_list<Parameters> parameters,
                std::initializer_list<SkImage*> sources, double id, Pending& pending) {
        if (!capacity_ || !budget_) return Match::fresh;
        SkPixmap top, base;
        auto* device = SkCanvasPriv::TopDevice(canvas);
        if (!device->peekPixels(&top) || !parent->peekPixels(&base) ||
            canvas != parent->getCanvas())
            return Match::fresh;
        const auto& clip = static_cast<SkBitmapDevice*>(device)->rasterClip();
        if (clip.clipShader()) return Match::fresh;
        const bool rectangular = !clip.isAA() && clip.bwRgn().isRect();
        pending.bounds = device->localToDevice().mapRect(rect).roundOut();
        if (!pending.bounds.intersect(clip.getBounds()) ||
            !pending.bounds.intersect(SkIRect::MakeWH(top.width(), top.height())))
            return Match::fresh;
        pending.info = top.info().makeDimensions(pending.bounds.size());
        pending.id = id;
        const size_t outputBytes = pending.info.computeMinByteSize();
        if (outputBytes > budget_ / 4) return Match::fresh;
        auto& key = pending.key;
        const auto add = [&](const void* pointer, size_t size) {
            if (!size) return true;
            if (size > budget_ / 2 - key.size()) return false;
            if (key.size() + size > key.capacity())
                key.reserve(std::min(budget_ / 2, std::max(key.size() + size, key.capacity() * 2)));
            const auto* bytes = static_cast<const unsigned char*>(pointer);
            key.insert(key.end(), bytes, bytes + size);
            return true;
        };
        const auto info = [&](const SkImageInfo& value) {
            const int metadata[] = {value.width(), value.height(),
                                    static_cast<int>(value.colorType()),
                                    static_cast<int>(value.alphaType())};
            const auto color = value.colorSpace() ? value.colorSpace()->serialize() : nullptr;
            const size_t size = color ? color->size() : 0;
            return add(metadata, sizeof(metadata)) && add(&size, sizeof(size)) &&
                   (!size || add(color->data(), size));
        };
        const auto rows = [&](const SkPixmap& pixels, const SkIRect& bounds) {
            for (int y = bounds.top(); y < bounds.bottom(); y++)
                if (!add(pixels.addr(bounds.left(), y),
                         bounds.width() * pixels.info().bytesPerPixel()))
                    return false;
            return true;
        };
        float matrix[16];
        device->localToDevice44().getColMajor(matrix);
        const size_t counts[] = {parameters.size(), sources.size()};
        const auto& surfaceProps = device->surfaceProps();
        const int props[] = {static_cast<int>(surfaceProps.flags()),
                             static_cast<int>(surfaceProps.pixelGeometry())};
        const float text[] = {surfaceProps.textContrast(), surfaceProps.textGamma()};
        if (!add(counts, sizeof(counts)) || !add(props, sizeof(props)) ||
            !add(text, sizeof(text)) || !add(matrix, sizeof(matrix)) ||
            !add(&rect, sizeof(rect)) || !info(top.info()))
            return Match::fresh;
        for (const auto& value : parameters)
            if (!add(&value.bytes, sizeof(value.bytes)) || !add(value.data, value.bytes))
                return Match::fresh;
        size_t index = 0;
        for (auto* source : sources) {
            int alias = -1;
            for (size_t prior = 0; prior < index; prior++)
                if (sources.begin()[prior] == source) {
                    alias = static_cast<int>(prior);
                    break;
                }
            if (!add(&alias, sizeof(alias))) return Match::fresh;
            index++;
            if (alias >= 0) continue;
            SkPixmap sampled;
            if (!source->peekPixels(&sampled) || !info(sampled.info()) ||
                !rows(sampled, SkIRect::MakeWH(sampled.width(), sampled.height())))
                return Match::fresh;
        }
        pending.before.resize(outputBytes);
        for (int y = 0; y < pending.bounds.height(); y++)
            std::memcpy(pending.before.data() + y * pending.info.minRowBytes(),
                        top.addr(pending.bounds.left(), pending.bounds.top() + y),
                        pending.info.minRowBytes());
        if (!rectangular) {
            pending.coverage.resize(pending.bounds.width() * pending.bounds.height());
            if (clip.isAA()) {
                if (static_cast<size_t>(clip.getBounds().width()) * clip.getBounds().height() > budget_)
                    return Match::fresh;
                SkMaskBuilder mask;
                clip.aaRgn().copyToMask(&mask);
                if (!mask.image()) return Match::fresh;
                const auto bounds = mask.bounds();
                for (int y = 0; y < pending.bounds.height(); y++)
                    std::memcpy(pending.coverage.data() + y * pending.bounds.width(),
                                mask.image() + (pending.bounds.top() + y - bounds.top()) *
                                    mask.rowBytes() + pending.bounds.left() - bounds.left(),
                                pending.bounds.width());
                SkMaskBuilder::FreeImage(mask.image());
            } else {
                for (int y = 0; y < pending.bounds.height(); y++)
                    for (int x = 0; x < pending.bounds.width(); x++)
                        pending.coverage[y * pending.bounds.width() + x] =
                            clip.bwRgn().contains(pending.bounds.left() + x,
                                                  pending.bounds.top() + y) ? 255 : 0;
            }
        }
        if (!pack(key) || key.capacity() + outputBytes > budget_) return Match::fresh;
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->id != id || it->key != key || !it->bounds.contains(pending.bounds) ||
                it->info.computeMinByteSize() > budget_ / 4) continue;
            const size_t rowBytes = it->info.minRowBytes();
            const size_t offset = (pending.bounds.top() - it->bounds.top()) * rowBytes +
                                 (pending.bounds.left() - it->bounds.left()) * top.info().bytesPerPixel();
            {
                std::vector<unsigned char> before(it->info.computeMinByteSize());
                uLongf size = before.size();
                if (uncompress(before.data(), &size, it->before.data(), it->before.size()) != Z_OK)
                    return Match::fresh;
                bool same = true;
                for (int y = 0; y < pending.bounds.height() && same; y++)
                    same = std::memcmp(before.data() + offset + y * rowBytes,
                                       pending.before.data() + y * pending.info.minRowBytes(),
                                       pending.info.minRowBytes()) == 0;
                if (!same) continue;
            }
            if (!it->coverage.empty() || !pending.coverage.empty()) {
                std::vector<unsigned char> coverage;
                if (!it->coverage.empty()) {
                    coverage.resize(it->bounds.width() * it->bounds.height());
                    uLongf size = coverage.size();
                    if (uncompress(coverage.data(), &size, it->coverage.data(),
                                   it->coverage.size()) != Z_OK) return Match::fresh;
                }
                bool same = true;
                for (int y = 0; y < pending.bounds.height() && same; y++)
                    for (int x = 0; x < pending.bounds.width(); x++) {
                        const unsigned char previous = coverage.empty() ? 255 :
                            coverage[(pending.bounds.top() - it->bounds.top() + y) *
                                     it->bounds.width() + pending.bounds.left() - it->bounds.left() + x];
                        const unsigned char current = pending.coverage.empty() ? 255 :
                            pending.coverage[y * pending.bounds.width() + x];
                        if (previous != current) { same = false; break; }
                    }
                if (!same) continue;
            }
            std::vector<unsigned char> pixels(it->info.computeMinByteSize());
            uLongf size = pixels.size();
            if (uncompress(pixels.data(), &size, it->pixels.data(), it->pixels.size()) != Z_OK)
                return Match::fresh;
            if (top.addr() != base.addr())
                parent->notifyContentWillChange(SkSurface::kRetain_ContentChangeMode);
            const bool written = top.addr() == base.addr()
                ? canvas->writePixels(pending.info, pixels.data() + offset, rowBytes,
                                      pending.bounds.left(), pending.bounds.top())
                : device->writePixels({pending.info, pixels.data() + offset, rowBytes},
                                      pending.bounds.left(), pending.bounds.top());
            if (!written)
                return Match::fresh;
            it->used = ++tick_;
            return Match::hit;
        }
        return Match::miss;
    }
    void store(SkCanvas* canvas, Pending&& pending) {
        SkPixmap pixmap;
        if (!SkCanvasPriv::TopDevice(canvas)->peekPixels(&pixmap)) return;
        std::vector<unsigned char> pixels(pending.info.computeMinByteSize());
        for (int y = 0; y < pending.bounds.height(); y++)
            std::memcpy(pixels.data() + y * pending.info.minRowBytes(),
                        pixmap.addr(pending.bounds.left(), pending.bounds.top() + y),
                        pending.info.minRowBytes());
        if (!pack(pixels) || !pack(pending.before) ||
            (!pending.coverage.empty() && !pack(pending.coverage))) return;
        Entry entry{std::move(pending.key), std::move(pending.before), std::move(pending.coverage),
                    std::move(pixels),
                    pending.bounds, pending.info, pending.id, ++tick_};
        const size_t size = cost(entry);
        if (size > budget_) return;
        size_t variants = 0;
        auto oldest = entries_.end();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->id != entry.id || it->key != entry.key) continue;
            variants++;
            if (oldest == entries_.end() || it->used < oldest->used) oldest = it;
        }
        if (variants >= 4) {
            bytes_ -= cost(*oldest);
            entries_.erase(oldest);
        }
        trim(1, size);
        bytes_ += size;
        entries_.push_back(std::move(entry));
    }

private:
    static bool pack(std::vector<unsigned char>& bytes) {
        std::vector<unsigned char> encoded(compressBound(bytes.size()));
        uLongf size = encoded.size();
        if (compress2(encoded.data(), &size, bytes.data(), bytes.size(), Z_BEST_SPEED) != Z_OK)
            return false;
        encoded.resize(size);
        encoded.shrink_to_fit();
        bytes = std::move(encoded);
        return true;
    }
    struct Entry {
        std::vector<unsigned char> key, before, coverage, pixels;
        SkIRect bounds;
        SkImageInfo info;
        double id;
        uint64_t used;
    };
    static size_t cost(const Entry& entry) {
        return sizeof(Entry) + entry.key.capacity() + entry.before.capacity() +
               entry.coverage.capacity() + entry.pixels.capacity();
    }
    void trim(size_t count, size_t size) {
        while (!entries_.empty() &&
               (entries_.size() + count > capacity_ || bytes_ > budget_ - size)) {
            const auto oldest =
                std::min_element(entries_.begin(), entries_.end(),
                                 [](const Entry& a, const Entry& b) { return a.used < b.used; });
            bytes_ -= cost(*oldest);
            entries_.erase(oldest);
        }
    }
    std::vector<Entry> entries_;
    size_t capacity_ = 0, budget_ = 0, bytes_ = 0;
    uint64_t tick_ = 0;
};
}  // namespace peach_uikit_glass
#endif
#endif
