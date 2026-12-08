#ifndef PEACH_SHA256_H
#define PEACH_SHA256_H

#include <array>
#include <cstdint>
#include <cstring>

namespace peach_hash {

inline uint32_t rotate(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }
inline std::array<uint8_t, 32> sha256(const uint8_t* bytes, uint32_t length) {
    static constexpr uint32_t k[] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t state[] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const auto compress = [&state](const uint8_t* block) {
        uint32_t w[64];
        for (unsigned i = 0; i < 16; ++i) {
            w[i] = (uint32_t(block[0]) << 24) | (uint32_t(block[1]) << 16) |
                   (uint32_t(block[2]) << 8) | uint32_t(block[3]);
            block += 4;
        }
        for (unsigned i = 16; i < 64; ++i) {
            const uint32_t s0 = rotate(w[i-15],7) ^ rotate(w[i-15],18) ^ (w[i-15] >> 3);
            const uint32_t s1 = rotate(w[i-2],17) ^ rotate(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=state[0],b=state[1],c=state[2],d=state[3],e=state[4],f=state[5],g=state[6],h=state[7];
        for (unsigned i = 0; i < 64; ++i) {
            const uint32_t t1 = h + (rotate(e,6)^rotate(e,11)^rotate(e,25)) + ((e&f)^(~e&g)) + k[i] + w[i];
            const uint32_t t2 = (rotate(a,2)^rotate(a,13)^rotate(a,22)) + ((a&b)^(a&c)^(b&c));
            h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        const uint32_t next[] = {a,b,c,d,e,f,g,h};
        for (unsigned i = 0; i < 8; ++i) state[i] += next[i];
    };
    const uint64_t bitLength = uint64_t(length) * 8;
    while (length >= 64) {
        compress(bytes);
        bytes += 64;
        length -= 64;
    }
    uint8_t tail[128]{};
    if (length) std::memcpy(tail, bytes, length);
    tail[length] = 0x80;
    const unsigned tailSize = length < 56 ? 64 : 128;
    for (unsigned i = 0; i < 8; ++i) {
        tail[tailSize - 1 - i] = uint8_t(bitLength >> (i * 8));
    }
    compress(tail);
    if (tailSize == 128) compress(tail + 64);
    std::array<uint8_t, 32> digest;
    for (unsigned i = 0; i < digest.size(); ++i)
        digest[i] = uint8_t(state[i / 4] >> (24 - (i % 4) * 8));
    return digest;
}

}  // namespace peach_hash

#endif
