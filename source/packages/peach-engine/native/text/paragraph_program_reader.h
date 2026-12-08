#pragma once
#include "paragraph_program_writer.h"
namespace peach_paragraph_program {
std::optional<ParagraphStyle> readStyle(const uint8_t* bytes, size_t length);
}
