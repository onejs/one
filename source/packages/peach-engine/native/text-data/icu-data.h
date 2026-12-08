#pragma once

#include <cstdint>
struct UText;

// demand bits follow the four resources in the pinned package's sorted table.
// negative lengths or null nonempty input return -1; malformed sequences use
// icu's own decoder. classification never constructs a break iterator.
extern "C" int peach_text_demand_utf8(const char* text, int32_t length);
extern "C" int peach_text_demand_utf16(const char16_t* text, int32_t length);
extern "C" int peach_text_data_ready();
extern "C" int peach_text_data_register(const void* bytes, int32_t length);
// zero means the dependency is available; otherwise this returns an icu error.
extern "C" int peach_text_require_utf8(const char* text, int32_t length);
extern "C" int peach_text_require_utf16(const char16_t* text, int32_t length);
// the compositor dispatches the first unmet dictionary request once per heap.
bool peach_text_take_data_request();
int peach_text_demand_utext(UText* text);

// the existing make ABI carries this read-only operation without creating a handle.
enum class PeachSkottieMakeMode : int { kTextPreflight = 2 };
