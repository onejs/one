#ifndef PEACH_DECODED_RESOURCE_H
#define PEACH_DECODED_RESOURCE_H

#include "include/core/SkData.h"
#include "src/core/SkChecksum.h"
#include "src/core/SkResourceCache.h"
#include <cstring>
#include <string>

extern "C" int peach_image_kit_version();

namespace peach_decoded_resource {

template <typename T>
struct Entry final : SkResourceCache::Rec {
    struct Key final : SkResourceCache::Key {
        Key(const void* bytes, size_t length, const std::string* scope) {
            static int local, remote;
            const auto seed = scope ? SkChecksum::Hash64(scope->data(), scope->size()) : 0;
            const auto hash = SkChecksum::Hash64(bytes, length, seed);
            fields[0] = static_cast<uint32_t>(hash);
            fields[1] = static_cast<uint32_t>(hash >> 32);
            fields[2] = static_cast<uint32_t>(peach_image_kit_version());
            init(scope ? &remote : &local, 0, sizeof fields);
        }

        uint32_t fields[3];
    };
    struct Lookup {
        const void* bytes;
        size_t length;
        sk_sp<T> resource;
    };

    Entry(const Key& key, const Lookup& source, size_t cost, const char* category)
        : key(key), encoded(SkData::MakeWithCopy(source.bytes, source.length)),
          resource(source.resource), cost(cost), category(category) {}

    const Key& getKey() const override { return key; }
    size_t bytesUsed() const override { return cost; }
    const char* getCategory() const override { return category; }

    static bool find(const Rec& rec, void* context) {
        const auto& cached = static_cast<const Entry&>(rec);
        auto& lookup = *static_cast<Lookup*>(context);
        if (cached.encoded->size() != lookup.length ||
            std::memcmp(cached.encoded->data(), lookup.bytes, lookup.length) != 0)
            return false;
        lookup.resource = cached.resource;
        return true;
    }

    Key key;
    sk_sp<SkData> encoded;
    sk_sp<T> resource;
    size_t cost;
    const char* category;
};

template <typename T, typename Decode, typename DecodedSize>
sk_sp<T> get(const void* bytes, size_t length, const char* category,
             Decode decode, DecodedSize decodedSize, const std::string* scope = nullptr) {
    if (!length) return nullptr;
    const auto limit = SkResourceCache::GetEffectiveSingleAllocationByteLimit();
    if (length > limit / 2) return decode();
    const typename Entry<T>::Key key(bytes, length, scope);
    typename Entry<T>::Lookup lookup{bytes, length, {}};
    if (SkResourceCache::Find(key, Entry<T>::find, &lookup)) return lookup.resource;
    lookup.resource = decode();
    if (lookup.resource) {
        const size_t entryBytes = sizeof(Entry<T>) + length;
        const size_t decodedBytes = decodedSize(*lookup.resource);
        if (entryBytes <= limit && decodedBytes <= limit - entryBytes)
            SkResourceCache::Add(new Entry<T>(key, lookup, entryBytes + decodedBytes, category));
    }
    return lookup.resource;
}

}  // namespace peach_decoded_resource

#endif
