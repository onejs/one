#include "icu-data.h"
#include "icu-dictionary-package.h"
#include "../core/sha256.h"
#include <emscripten/emscripten.h>
#include <unicode/uchar.h>
#include <unicode/uscript.h>
#include <unicode/udata.h>
#include <unicode/utext.h>
#include <unicode/utf8.h>
#include <unicode/utf16.h>
#include <atomic>
#include <cstdlib>
#include <cstring>

namespace {
void* retained;
enum class DataRequest { none, pending, dispatched };
std::atomic<DataRequest> dataRequest{DataRequest::none};
int demand(UChar32 c) {
    if (c < 0x0e00 || u_getIntPropertyValue(c, UCHAR_LINE_BREAK) != U_LB_COMPLEX_CONTEXT) return 0;
    switch (u_getIntPropertyValue(c, UCHAR_SCRIPT)) {
        case USCRIPT_MYANMAR: return 1;
        case USCRIPT_KHMER: return 2;
        case USCRIPT_LAO: return 4;
        case USCRIPT_THAI: return 8;
        default: return 0;
    }
}
bool authentic(const uint8_t* bytes, uint32_t length) {
    const auto digest = peach_hash::sha256(bytes, length);
    return std::memcmp(digest.data(), peach_dictionary_sha256, digest.size()) == 0;
}
int require(int mask) {
    if (mask < 0) return U_ILLEGAL_ARGUMENT_ERROR;
    if (!mask || peach_text_data_ready()) return U_ZERO_ERROR;
    auto state = DataRequest::none;
    dataRequest.compare_exchange_strong(state, DataRequest::pending, std::memory_order_relaxed);
    return U_MISSING_RESOURCE_ERROR;
}
}
bool peach_text_take_data_request() {
    if (dataRequest.load(std::memory_order_relaxed) != DataRequest::pending) return false;
    auto state = DataRequest::pending;
    return dataRequest.compare_exchange_strong(state, DataRequest::dispatched, std::memory_order_relaxed) &&
        !peach_text_data_ready();
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_text_demand_utf8(const char* text, int32_t length) {
    if (length < 0 || (!text && length)) return -1;
    int mask = 0;
    for (int32_t i = 0; i < length;) { UChar32 c; U8_NEXT(text, i, length, c); mask |= demand(c); }
    return mask;
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_text_demand_utf16(const char16_t* text, int32_t length) {
    if (length < 0 || (!text && length)) return -1;
    int mask = 0;
    for (int32_t i = 0; i < length;) { UChar32 c; U16_NEXT(text, i, length, c); mask |= demand(c); }
    return mask;
}
int peach_text_demand_utext(UText* text) {
    if (!text) return -1;
    const int64_t saved = utext_getNativeIndex(text);
    utext_setNativeIndex(text, 0);
    int mask = 0;
    for (UChar32 c = utext_next32(text); c >= 0; c = utext_next32(text)) mask |= demand(c);
    utext_setNativeIndex(text, saved);
    return mask;
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_text_data_ready() {
#ifdef PEACH_ICU_FULL_CONTROL
    return 1;
#else
    return retained != nullptr;
#endif
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_text_require_utf8(const char* text, int32_t length) {
    if (length < 0 || (!text && length)) return U_ILLEGAL_ARGUMENT_ERROR;
    return peach_text_data_ready() ? U_ZERO_ERROR : require(peach_text_demand_utf8(text, length));
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_text_require_utf16(const char16_t* text, int32_t length) {
    if (length < 0 || (!text && length)) return U_ILLEGAL_ARGUMENT_ERROR;
    return peach_text_data_ready() ? U_ZERO_ERROR : require(peach_text_demand_utf16(text, length));
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_text_data_register(const void* input, int32_t length) {
    if (!input || length != peach_dictionary_length) return U_INVALID_FORMAT_ERROR;
    const auto* bytes = static_cast<const uint8_t*>(input);
    // generated prefix includes the original header, package table, names and padding.
    // exact payload lengths and all four resource signatures are bound by sha256.
    if (std::memcmp(bytes, peach_dictionary_prefix, sizeof(peach_dictionary_prefix)) || !authentic(bytes, length)) return U_INVALID_FORMAT_ERROR;
    if (retained) return U_ZERO_ERROR;
    void* allocation = std::malloc(length + 15);
    if (!allocation) return U_MEMORY_ALLOCATION_ERROR;
    void* aligned = reinterpret_cast<void*>((reinterpret_cast<uintptr_t>(allocation) + 15) & ~uintptr_t(15));
    std::memcpy(aligned, bytes, length);
    UErrorCode status = U_ZERO_ERROR;
    udata_setCommonData(aligned, &status);
    if (U_FAILURE(status)) { std::free(allocation); return status; }
    // icu retains this address for the heap lifetime; caller bytes may be freed.
    retained = allocation;
    return U_ZERO_ERROR;
}
