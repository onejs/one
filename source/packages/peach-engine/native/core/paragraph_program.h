#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace peach_paragraph_program {
void remember(const void* paragraph, const uint8_t* program, size_t length);
void forget(const void* paragraph);
const std::vector<uint8_t>* remembered(const void* paragraph);
}
