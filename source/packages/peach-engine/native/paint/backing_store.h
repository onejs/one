#ifndef PEACH_PAINT_BACKING_STORE_H_
#define PEACH_PAINT_BACKING_STORE_H_

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <list>
#include <unordered_map>
#include <utility>
#include <vector>

#include "recorded_program.h"
#include "surface_snapshot.h"

namespace peach_layer {

// also includes destination snapshots, strips and frame runs.
inline double motionBytes = 0;

struct Backing {
    sk_sp<SkImage> image;
    SkRect bounds;
    double dpr;
    double bytes;
    bool motion = false;
};

class BackingStore {
public:
    explicit BackingStore(double& ledger) : ledger_(ledger) {}
    ~BackingStore() { clear(); }
    BackingStore(const BackingStore&) = delete;
    BackingStore& operator=(const BackingStore&) = delete;

    const Backing* find(SkCanvas* canvas, const sk_sp<SkPicture>& picture, double dpr) {
        const Image* image = findImage(canvas, picture, dpr);
        return image ? &image->backing : nullptr;
    }

    uint64_t revision(const sk_sp<SkPicture>& picture) const {
        if (contents_.empty() || !picture) return 0;
        const auto content = contents_.find(picture->uniqueID());
        return content == contents_.end() ? 0 : content->second.revision;
    }

    uint64_t evictRevision() const { return evictRevision_; }

    bool setMotion(SkCanvas* canvas, const sk_sp<SkPicture>& picture, double dpr, bool selected) {
        if (contents_.empty() || !picture) return false;
        const auto content = contents_.find(picture->uniqueID());
        if (content == contents_.end()) return false;
        canvas = peach_recorded::ProgramCanvas::target(canvas);
        const void* owner = imageOwner(canvas);
        const auto& colorInfo = canvas->imageInfo().colorInfo();
        for (Image& image : content->second.images) {
            if (image.owner == owner && image.backing.dpr == dpr &&
                image.info.colorInfo() == colorInfo) {
                if (image.backing.motion != selected) {
                    image.backing.motion = selected;
                    content->second.revision = ++revision_;
                    return true;
                }
                return false;
            }
        }
        return false;
    }

    // only immutable, destination-independent pictures; pointers last until mutation.
    const Backing* raster(SkCanvas* canvas, const sk_sp<SkPicture>& picture,
                          const SkRect& localBounds, double dpr, double maxSidePx,
                          double maxTotalBytes, double frameMs, bool& rastered) {
        rastered = false;
        if (!picture || !localBounds.isFinite() || localBounds.isEmpty() ||
            !(dpr > 0) || !std::isfinite(dpr))
            return nullptr;
        const double left = std::floor(localBounds.left() * dpr);
        const double top = std::floor(localBounds.top() * dpr);
        const double right = std::ceil(localBounds.right() * dpr);
        const double bottom = std::ceil(localBounds.bottom() * dpr);
        const double width = right - left, height = bottom - top;
        if (!(width > 0 && height > 0 && width <= maxSidePx && height <= maxSidePx) ||
            width > std::numeric_limits<int>::max() ||
            height > std::numeric_limits<int>::max())
            return nullptr;
        const SkRect bounds = SkRect::MakeLTRB(static_cast<float>(left / dpr),
                static_cast<float>(top / dpr), static_cast<float>(right / dpr),
                static_cast<float>(bottom / dpr));
        if (!bounds.isFinite() || bounds.isEmpty()) return nullptr;
        canvas = peach_recorded::ProgramCanvas::target(canvas);
        const void* owner = imageOwner(canvas);
        const SkImageInfo info = canvas->imageInfo().makeWH(static_cast<int>(width),
                                                           static_cast<int>(height));
        if (!makeRoom(0, maxTotalBytes)) return nullptr;
        auto content = contents_.find(picture->uniqueID());
        if (content != contents_.end()) {
            auto& images = content->second.images;
            for (auto image = images.begin(); image != images.end(); ++image) {
                if (image->owner != owner || image->backing.dpr != dpr ||
                    image->info.colorInfo() != info.colorInfo())
                    continue;
                if (image->backing.bounds == bounds && image->info == info) {
                    image->recent->frameMs = frameMs;
                    image->canvas = canvas;
                    recent_.splice(recent_.end(), recent_, image->recent);
                    return &image->backing;
                }
                eraseImage(content->second, image);
                if (images.empty()) contents_.erase(content);
                break;
            }
        }
        const double estimate = static_cast<double>(info.minRowBytes()) * height;
        if (!makeRoom(estimate, maxTotalBytes, frameMs)) return nullptr;
        sk_sp<SkSurface> surface = canvas->makeSurface(info);
        if (!surface) return nullptr;
        SkCanvas* target = surface->getCanvas();
        target->clear(SK_ColorTRANSPARENT);
        target->scale(static_cast<float>(dpr), static_cast<float>(dpr));
        target->translate(-bounds.left(), -bounds.top());
        peach_recorded::draw(target, picture.get());
        sk_sp<SkImage> image = peach_surface_snapshot::take(std::move(surface));
        if (!image) return nullptr;
        const double bytes = std::max(estimate, static_cast<double>(image->textureSize()));
        if (!makeRoom(bytes, maxTotalBytes, frameMs)) return nullptr;
        Content& contentOwner = contents_[picture->uniqueID()];
        contentOwner.picture = picture;
        contentOwner.revision = ++revision_;
        recent_.push_back({picture->uniqueID(), image->uniqueID(), frameMs});
        contentOwner.images.push_back({{std::move(image), bounds, dpr, bytes}, owner, canvas, info,
                                std::prev(recent_.end())});
        ledger_ += bytes;
        bytes_ += bytes;
        rastered = true;
        return &contentOwner.images.back().backing;
    }

    // shared-ledger allocations evict local backings before refusing new content.
    bool makeRoom(double bytes, double maxTotalBytes, double frameMs = 0) {
        if (!(bytes >= 0 && maxTotalBytes >= bytes) || !std::isfinite(maxTotalBytes))
            return false;
        while (ledger_ + bytes > maxTotalBytes && !recent_.empty()) {
            const Key key = recent_.front();
            // once this frame's visible pictures fill the budget, replay the rest directly.
            if (frameMs > 0 && key.frameMs == frameMs) return false;
            auto content = contents_.find(key.picture);
            auto& images = content->second.images;
            for (auto image = images.begin(); image != images.end(); ++image) {
                if (image->backing.image->uniqueID() != key.image) continue;
                eraseImage(content->second, image);
                break;
            }
            if (images.empty()) contents_.erase(content);
        }
        return ledger_ + bytes <= maxTotalBytes;
    }

    void release(const sk_sp<SkPicture>& picture) {
        if (contents_.empty() || !picture) return;
        const auto content = contents_.find(picture->uniqueID());
        if (content == contents_.end()) return;
        for (const Image& image : content->second.images) {
            ledger_ -= image.backing.bytes;
            bytes_ -= image.backing.bytes;
            recent_.erase(image.recent);
        }
        contents_.erase(content);
        ++revision_;
        ++evictRevision_;
    }

    // drops what a disposed surface drew last. every graphite surface shares one recorder,
    // so the owner alone would name the images of surfaces that still draw.
    void clearFor(SkCanvas* canvas) {
        canvas = peach_recorded::ProgramCanvas::target(canvas);
        for (auto content = contents_.begin(); content != contents_.end();) {
            auto& images = content->second.images;
            for (auto image = images.begin(); image != images.end();) {
                if (image->canvas == canvas) image = eraseImage(content->second, image);
                else ++image;
            }
            if (images.empty()) content = contents_.erase(content);
            else ++content;
        }
    }

    // settled-idle cleanup and device loss release every density together.
    void clear() {
        ledger_ -= bytes_;
        bytes_ = 0;
        recent_.clear();
        contents_.clear();
        ++revision_;
        ++evictRevision_;
    }

    double bytes() const { return bytes_; }
    size_t images() const { return recent_.size(); }

private:
    struct Key {
        uint32_t picture;
        uint32_t image;
        double frameMs;
    };
    struct Image {
        Backing backing;
        const void* owner;
        const SkCanvas* canvas;
        SkImageInfo info;
        std::list<Key>::iterator recent;
    };
    struct Content {
        sk_sp<SkPicture> picture;
        uint64_t revision = 0;
        std::vector<Image> images;
    };

    Image* findImage(SkCanvas* canvas, const sk_sp<SkPicture>& picture, double dpr) {
        if (contents_.empty() || !picture) return nullptr;
        const auto content = contents_.find(picture->uniqueID());
        if (content == contents_.end()) return nullptr;
        canvas = peach_recorded::ProgramCanvas::target(canvas);
        const void* owner = imageOwner(canvas);
        for (Image& image : content->second.images)
            if (image.owner == owner && image.backing.dpr == dpr &&
                image.info.colorInfo() == canvas->imageInfo().colorInfo())
                return &image;
        return nullptr;
    }

    std::vector<Image>::iterator eraseImage(Content& content, std::vector<Image>::iterator image) {
        ledger_ -= image->backing.bytes;
        bytes_ -= image->backing.bytes;
        recent_.erase(image->recent);
        const auto next = content.images.erase(image);
        content.revision = ++revision_;
        ++evictRevision_;
        return next;
    }

    static const void* imageOwner(SkCanvas* canvas) {
        SkSurface* surface = canvas->getSurface();
        if (!surface) return nullptr;
#ifdef SK_GRAPHITE
        if (surface->recorder()) return surface->recorder();
#endif
        return surface->recordingContext();
    }

    double& ledger_;
    double bytes_ = 0;
    uint64_t revision_ = 0;
    uint64_t evictRevision_ = 0;
    std::list<Key> recent_;
    std::unordered_map<uint32_t, Content> contents_;
};

inline BackingStore backings(motionBytes);

}  // namespace peach_layer

#endif
