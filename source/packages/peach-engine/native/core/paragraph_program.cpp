#include "paragraph_program.h"
#include <unordered_map>

namespace peach_paragraph_program {
namespace {
std::unordered_map<const void*, std::vector<uint8_t>> built;
}
void remember(const void* paragraph, const uint8_t* program, size_t length) {
    if (!paragraph) return;
    if (!program || !length) built[paragraph].clear();
    else built[paragraph].assign(program, program + length);
}
void forget(const void* paragraph) { built.erase(paragraph); }
const std::vector<uint8_t>* remembered(const void* paragraph) {
    const auto found = built.find(paragraph);
    return found == built.end() ? nullptr : &found->second;
}
}
