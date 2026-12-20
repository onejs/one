#pragma once

#include <cstddef>
#include <cstdint>

#if defined(PEACH_SANITIZE_EXTERNAL_SKIA) && !defined(SkASAN_DEFINED)
// prebuilt libskia.a and skparagraph are compiled without SK_SANITIZE_ADDRESS;
// keeping SkTArray's layout identical avoids sized-delete mismatches under ASan.
#define SkASAN_DEFINED
static inline void sk_asan_poison_memory_region(void const volatile*, size_t) {}
static inline void sk_asan_unpoison_memory_region(void const volatile*, size_t) {}
static inline int sk_asan_address_is_poisoned(void const volatile*) { return 0; }
#endif

#ifdef __EMSCRIPTEN__
#include <yoga/YGMacros.h>
// yoga is internal to the closure wasm abi
#undef YG_EXPORT
#define YG_EXPORT
#endif

