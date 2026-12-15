#pragma once
#include <cstddef>
#include <cstdint>

enum class PeachGifSkottieMakeMode : int { kSourcePreflight = 3 };
struct PeachGifAbi;
bool peach_gif_sniff(const void*, size_t);
bool peach_gif_take_picture_decoder_request();
extern "C" int peach_gif_ready();
extern "C" int peach_gif_require(const void*, uint32_t);
extern "C" int peach_gif_install(const PeachGifAbi*);
extern "C" int peach_gif_assets_status(uint32_t, uintptr_t, uintptr_t, uintptr_t);
int peach_archive_inflate_raw(const uint8_t*, size_t, uint8_t*, size_t);
uint32_t peach_scene_deflate(const uint8_t*, uint32_t, const uint8_t*, uint32_t,
                             uint8_t*, uint32_t);
bool peach_scene_inflate(const uint8_t*, uint32_t, const uint8_t*, uint32_t,
                         uint8_t*, uint32_t);
decltype(peach_scene_deflate) peach_scene_deflate_raw;
decltype(peach_scene_inflate) peach_scene_inflate_raw;
#ifdef PEACH_GUEST
// the guest has no demand-loaded codec module to wait for.
inline bool peach_gif_require_picture_decoder() { return true; }
inline int peach_archive_inflate(const uint8_t* data, size_t size, uint8_t* output, size_t length) {
    return peach_archive_inflate_raw(data, size, output, length);
}
#else
int peach_archive_inflate(const uint8_t*, size_t, uint8_t*, size_t);
bool peach_gif_require_picture_decoder();
#endif

#ifdef PEACH_GIF_INTERNAL_ABI
#include "include/codec/SkCodec.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkStream.h"
#include "include/encode/SkJpegEncoder.h"
#include "include/encode/SkPngEncoder.h"
#include "include/encode/SkWebpEncoder.h"
#include <memory>

using PeachGifDataDecode = std::unique_ptr<SkCodec> (*)(sk_sp<const SkData>, SkCodec::Result*, SkCodecs::DecodeContext);
using PeachGifStreamDecode = std::unique_ptr<SkCodec> (*)(std::unique_ptr<SkStream>, SkCodec::Result*, SkCodecs::DecodeContext);

constexpr uint32_t kPeachGifAbiVersion = 7;

struct PeachGifAbi {
    uint32_t version;
    uint32_t backend;

    PeachGifDataDecode bmp_data;
    PeachGifStreamDecode bmp_stream;
    PeachGifDataDecode gif_data;
    PeachGifStreamDecode gif_stream;
    PeachGifDataDecode ico_data;
    PeachGifStreamDecode ico_stream;
    PeachGifDataDecode jpeg_data;
    PeachGifStreamDecode jpeg_stream;
    PeachGifDataDecode png_data;
    PeachGifStreamDecode png_stream;
    PeachGifDataDecode wbmp_data;
    PeachGifStreamDecode wbmp_stream;
    PeachGifDataDecode webp_data;
    PeachGifStreamDecode webp_stream;

    sk_sp<SkData> (*png_encode)(GrDirectContext*, const SkImage*, const SkPngEncoder::Options&);
    bool (*png_encode_pixmap)(SkWStream*, const SkPixmap&, const SkPngEncoder::Options&);
    sk_sp<SkData> (*jpeg_encode)(GrDirectContext*, const SkImage*, const SkJpegEncoder::Options&);
    sk_sp<SkData> (*webp_encode)(GrDirectContext*, const SkImage*, const SkWebpEncoder::Options&);

    uint32_t (*png_create_info_struct)(uint32_t);
    uint32_t (*png_create_read_struct)(uint32_t, uint32_t, uint32_t, uint32_t);
    void (*png_destroy_read_struct)(uint32_t, uint32_t, uint32_t);
    void (*png_error)(uint32_t, uint32_t);
    uint32_t (*png_get_error_ptr)(uint32_t);
    uint32_t (*png_get_IHDR)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    uint32_t (*png_get_io_ptr)(uint32_t);
    uint32_t (*png_get_valid)(uint32_t, uint32_t, uint32_t);
    void (*png_read_end)(uint32_t, uint32_t);
    void (*png_read_image)(uint32_t, uint32_t);
    void (*png_read_info)(uint32_t, uint32_t);
    void (*png_read_update_info)(uint32_t, uint32_t);
    void (*png_set_expand_gray_1_2_4_to_8)(uint32_t);
    void (*png_set_filler)(uint32_t, uint32_t, uint32_t);
    void (*png_set_gray_to_rgb)(uint32_t);
    uint32_t (*png_set_interlace_handling)(uint32_t);
    uint32_t (*png_set_longjmp_fn)(uint32_t, uint32_t, uint32_t);
    void (*png_set_packing)(uint32_t);
    void (*png_set_palette_to_rgb)(uint32_t);
    void (*png_set_read_fn)(uint32_t, uint32_t, uint32_t);
    void (*png_set_read_user_transform_fn)(uint32_t, uint32_t);
    void (*png_set_strip_16)(uint32_t);
    void (*png_set_tRNS_to_alpha)(uint32_t);

    uint32_t (*z_compress2)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    uint32_t (*z_compress_bound)(uint32_t);
    uint32_t (*z_uncompress)(uint32_t, uint32_t, uint32_t, uint32_t);

    sk_sp<SkImage> (*decode_image_resource)(uintptr_t, size_t, int, int, uintptr_t);

    uintptr_t (*uiimage_decode)(const uint8_t*, size_t, double*);
    uintptr_t (*uiimage_create)(const uint8_t*, size_t, int, int);
    uintptr_t (*uiimage_pixels)(uintptr_t, int);
    uintptr_t (*uiimage_encode)(uintptr_t, int, double, int, double, int, int, uint32_t*);
    void (*uiimage_release)(uintptr_t);
    uintptr_t (*photolibrary_encode)(uintptr_t, int, uint32_t*);
    // adopts a malloc allocation from the shared canvaskit heap.
    uintptr_t (*imagesource_create)(const uint8_t*, size_t, double*);
    double (*imagesource_duration)(uintptr_t, int);
    uintptr_t (*imagesource_frame)(uintptr_t, int);
    void (*imagesource_release)(uintptr_t);
    int (*bitmap_draw)(uint8_t*, int, int, const uint8_t*, int, int, double, double, double, double, int);
    int (*bitmap_paint)(uint8_t*, int, int, int, int, const double*, int, const uint8_t*, int, int);
    int (*archive_inflate)(const uint8_t*, size_t, uint8_t*, size_t);
    decltype(peach_scene_deflate)* scene_deflate;
    decltype(peach_scene_inflate)* scene_inflate;
};

const PeachGifAbi* peach_codec_installed_abi();
void peach_uiimage_fill_abi(PeachGifAbi&);
#endif
