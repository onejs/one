#pragma once

#include <cstdint>

// one file at a time: open it, write the blocks of each level and face, then close it
extern "C" {
// {width, height, levels, faces}, or null when the file holds no Basis Universal data
const uint32_t* ktx2_open(const uint8_t* data, uint32_t size);
bool ktx2_level(uint32_t level, uint32_t face, bool astc, uint8_t* out, uint32_t blocks);
void ktx2_close();
}
