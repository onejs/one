#ifndef PEACH_PAINT_IMAGE_PAINT_H_
#define PEACH_PAINT_IMAGE_PAINT_H_

#include "../core/pixel_surface.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkSurface.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// an image node's draw (react native Image, an svg image, a native image
// view): its placement in the content box, its sampling, iOS blur and cap
// insets, repeat tiling, tint, mirroring, pixel snapping and wireframe
// contours. javascript resolves the image and the draw's context into the
// input lanes; image_paint_wasm.cpp authors the rest from the slot's published
// props and derives its premultiplied, blurred and capped images, and an
// immediate draw and a slot's record both draw them here.
namespace peach_image_paint {
void observeRetirement();
sk_sp<SkShader> tiledImageShader(SkImage* image, SkSize size, const SkRect& tile, SkPoint origin);
int drawEmbedded(int slot, SkCanvas* canvas, SkSurface* surface, double x, double y,
                 double w, double h, int mode, double horizontal, double vertical, bool recording, double dpr);

enum Lane {
    kImage = 0,           // the node's source image, then the image the draw samples
    kPatches = 1,         // a capped repeat's nine patches, 0 for an empty tile
    kFlags = 10,
    kX = 11, kY = 12, kW = 13, kH = 14,
    kPad = 15,            // left, top, right, bottom
    kRadii = 19,          // the content box clip's tl, tr, br, bl
    kShape = 23,          // its continuous corner shape, -1 for none
    kSourceScale = 24,    // image pixels per point
    kSlices = 25,         // cap insets or the normalized contents center
    kAlpha = 29,          // the load fade
    kTint = 30,           // SrcIn tint rgba, alpha below 0 for none
    kMultiplier = 34,     // a native color multiplier's rgb
    kSampling = 37,       // 0 automatic, 1 linear, 2 nearest, 3 nearest magnification, 4 nearest minification, 5/6 trilinear
    kPending = 38,        // device scale a recording's replay applies, else 1
    kDpr = 39,
    kWireInk = 40,
    kWirePaper = 44,
    kMode = 48,           // peach_image::ResizeMode
    // peach_image::place input, whose 0 and 2 to 5 the draw writes; with
    // kPlaced, its output instead
    kPlacement = 49,
    kNode = 75,           // the node's id in the image cache
    kBlurRadius = 76,     // react native's blurRadius, 0 for none
    kLanes = 77,
    // outputs after a draw: source and destination rects, device scale, and 1
    // when it stored a derived image against the node's cache entry
    kOutSrc = 77,
    kOutDst = 81,
    kOutDeviceScale = 85,
    kOutStored = 86,
    // what javascript supplies beside the slot's published props
    kInSlot = 87,
    kInKitVersion = 88,
    kInBlurRadius = 89,    // props.blurRadius this frame, NaN unless a number
    kInStyleTint = 90,     // the style's parsed tint rgba, alpha below 0 for none
    kInContext = 94,       // Context flags
    kInResizeMode = 95,    // peach_image::ResizeMode the draw resolved
    kInHorizontal = 96,    // an svg image's content position, NaN when unset
    kInVertical = 97,
    kInFrameTime = 98,     // the renderer's frame time in ms
    kInBorderSlot = 99,    // the border record holding a continuous corner, -1 for none
    kBuffer = 100,
};

enum Context {
    kContextGpu = 1,
    kContextRecording = 2,     // a boundary recording, replayed at device scale
    kContextWireframe = 4,
    kContextMipmaps = 8,
    kContextMirrored = 16,
    kContextIntrinsic = 32,
    kContextNoFade = 64,
    kContextImageFade = 256,   // the personality fades a loaded image in
    kContextSwiftSnap = 512,   // the personality snaps a swiftui image to device pixels
    kContextDark = 1024,
};

// authoring failures, named for javascript to throw
enum AuthorError {
    kAuthorTint = -2,
    kAuthorSampling = -3,
    kAuthorMultiplier = -4,
    kAuthorSourceRectShape = -5,
    kAuthorSourceRectSize = -6,
};

enum Flag {
    kRN = 1,              // react native's Image
    kPointScale = 2,      // swiftui's image scale sets the point size
    kBlurred = 4,
    kCapPatches = 8,      // kPatches hold the nine patches
    kMirrored = 16,       // laid out right to left
    kSwiftSnap = 32,      // swiftui snaps the image origin to device pixels
    kMipmaps = 64,
    kGpu = 128,
    kLive = 256,          // a live frame or app snapshot
    kWireframe = 512,
    kIntrinsic = 1024,    // a zero box side takes the image's size
    kMultiply = 2048,     // kMultiplier replaces the tint
    kPlaced = 4096,       // kPlacement holds a resolved placement
    kPremultiply = 8192,  // sample unpremultiplied pixels premultiplied
    kContentsCenter = 16384,  // kSlices stores x, y, width, height
    kLiveHasAlpha = 32768,
    kShrunkSurface = 65536,  // the surface is below its device's scale
};

inline constexpr int kNearestMagnification = 3;
inline constexpr int kNearestMinification = 4;
inline constexpr int kTrilinear = 5;
inline constexpr int kTrilinearNearest = 6;

// what the draw sampled with; kSampleNone drew nothing
enum Sampling {
    kSampleNone, kSampleLinear, kSampleNearest, kSampleExact, kSampleMipmapped, kSampleCubic,
    kSampleRepeat,
};

// a slot's retained draw, as the walk replays it at its box
struct Record {
    bool live = false;
    uint64_t leafRevision = 0;
    double boxWidth = 0, boxHeight = 0;
    sk_sp<SkImage> image;
    mutable sk_sp<SkImage> mipmapped;
    uint64_t liveFrameRevision = 0;
    sk_sp<SkImage> patches[9];
    std::shared_ptr<peach_pixel_surface::Pin> surfacePixels;
    double lanes[kLanes] = {};
};

// draws the lanes at x, y in a w by h box, clipped to the content box with
// `radii`; `surface` backs wireframe contour targets and may be null outside
// wireframe. `out` takes the output lanes, or is null
int draw(SkCanvas* canvas, SkSurface* surface, const double* lanes, SkImage* image,
         SkImage* const patches[9], double x, double y, double w, double h,
         const double* radii, double* out);

void drawPictureContours(SkCanvas* canvas, SkSurface* surface, const SkPicture& picture,
                         double pending, double dpr);

// draws a simple pre-placed image directly into an already-clipped box without
// repeating placement or adding a redundant inner clipRect
void drawPreplacedUnclipped(SkCanvas* canvas, const double* lanes, SkImage* image,
                            double x, double y, const double placed[10]);

// a slot's record from the lanes javascript wrote
Record makeRecord(const double* lanes);

// the raster archive holds dimensions, alpha type, color space and RGBA pixels
sk_sp<const SkData> rasterImage(SkImage* image, bool pack = false);
sk_sp<const SkData> tryIndexedRaster(const SkPixmap& pixmap, size_t maxBytes);
sk_sp<SkImage> rasterImage(const void* bytes, size_t length);
sk_sp<SkImage> remoteRasterImage(const void* bytes, size_t length);
bool validPictureImageSize(const void* bytes, size_t length);
sk_sp<SkImage> encodedPictureImage(const void* bytes, size_t length);
// an undecoded image that serializes to its encoded bytes, sized from its header
// and never larger than the device pixels it draws into
sk_sp<SkImage> encodedCanvasImage(const void* bytes, size_t length, SkISize drawn);
// a local producer can keep a picture and its shared assets together while its leaf travels
struct PictureSource {
    static inline PictureSource* (*lookup)(int slot) = nullptr;
    static PictureSource* at(int slot) { return lookup ? lookup(slot) : nullptr; }
    virtual ~PictureSource() = default;
    virtual SkPicture* picture() const = 0;
    virtual void archive(int slot, SkPicture* picture) = 0;
    virtual std::span<const uint8_t> publish(std::span<const uint8_t> leaf,
                                            std::vector<double>* offers) = 0;
};
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
// a picture's encoded image as a compositor frame draws it: GPU pixels decoded
// off this thread, or null with `pending` set while that decode runs.
sk_sp<SkImage> compositorPictureImage(const void* bytes, size_t length, int waitingSlot,
                                      bool& pending);
struct SharedPictureImage;
struct PictureVariant {
    std::string uri;
    sk_sp<const SkData> bytes;
    sk_sp<SkImage> reference;
    void init(sk_sp<const SkData> encoded, SkISize size);
    void offer(std::vector<double>& offers) const;
};
// a picture's large encoded images as a remote viewer receives them: each is a
// source whose draws name a variant at the size the viewer shows it, a shared
// scene raster appended to `offers` as uri and bytes, so it crosses the wire and
// decodes once however often the picture changes
class RemotePictureImages {
public:
    explicit RemotePictureImages(std::vector<double>& offers) : offers_(offers) {}
    // the image a picture reads for encoded bytes
    sk_sp<SkImage> read(const void* bytes, size_t length);
    // the variant a draw of `image` names when it shows `scale` of its pixels per
    // pixel, null when `image` is no source
    sk_sp<SkImage> draw(const SkImage* image, float scale);
    bool sources() const { return !sources_.empty(); }
    // some draw named a coarser variant while the one it shows is made
    bool provisional() const { return provisional_; }

private:
    std::vector<double>& offers_;
    std::unordered_map<uint32_t, SharedPictureImage*> sources_;
    std::vector<const PictureVariant*> offered_;
    bool provisional_ = false;
};
// makes the variants draws wait for, within a publish's budget
void refineRemotePictureImages();
// whether a draw still waits for a variant
bool remotePictureImagesWaiting();
// counts variants made, so a picture that named a coarser one knows to send again
uint64_t remotePictureVariantsMade();
// the shared rasters no scene offered since the last publish can go
void retireRemotePictureImages();
#endif
// the shared raster uri a remote picture image names, empty for an inline image
std::string_view pictureImageReference(const void* bytes, size_t length);

// realizes a scene image record from its inline raster or decoded cache entry
bool storeImported(int slot, double dpr, SkSurface* surface, sk_sp<SkImage> image = {});
// keeps the shared files a scroll could reach next decoded, and those far away as files only
void decodeNearbyFiles();
// a shared file too far from its window to decode
bool distantFile(int slot);
// a shared file's slot shows the picture before it until its own is decoded
bool holdsFile(int slot);

// retained pixels named by guestBitmapKey in an image record; id zero is a
// controller snapshot backed by the local compositor
struct GuestBitmap {
    uint64_t id;
    sk_sp<SkImage> image;
    std::optional<peach_pixel_surface::Record> surface;
    std::shared_ptr<peach_pixel_surface::Pin> pin;
};

std::string guestBitmapKey(uint32_t scope, uint32_t id);
const GuestBitmap* guestBitmap(std::string_view key);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
// the width a remote viewer needs a guest bitmap leaf packed at: the device pixels
// a box of `width` by `height` points fills, or 0 for a leaf with no guest bitmap
int guestBitmapRasterWidth(const peach_pixel_surface::Pin& pin, const double* lanes, double width, double height);
// its pixels packed at that width, with the leaf's image lanes rescaled to match
std::span<const uint8_t> guestBitmapRaster(const peach_pixel_surface::Pin& pin, double* lanes, int width,
                                           std::string_view* uri);
// promotes a large inline image raster leaf to a WebP-encoded content-addressed shared raster
std::span<const uint8_t> sharedInlineRaster(std::span<const uint8_t> raster, std::string_view* uri);
#endif
void holdGuestBitmap(const std::string& key, GuestBitmap bitmap);
void dropGuestBitmap(const std::string& key);
void dropGuestBitmaps(uint32_t scope);

// lets the wireframe contour targets backed by `surface` go
void disposeContourTargets(SkSurface* surface);

// a record placed by its caller: the image's src rect in pixels, its
// destination offset and size in the content box inside pad
Record placedRecord(SkImage* image, const double pad[4], const SkRect& src, double offsetX,
                    double offsetY, double width, double height, bool repeat,
                    const float tint[4], float alpha);

// authors and resolves a ready live image leaf natively for walk.cpp::paintLeaf;
// returns 1 on success, 0 to fall back to javascript
int prepareLiveRecord(int slot, int node, SkSurface* surface, double x, double y, double w,
                      double h, double dpr, bool gpu, bool recording, Record& outRecord,
                      bool& outNeedsResolve);

// swaps the current frame onto a cached live image record
bool updateLiveImage(Record& record, SkImage* nextImage, bool needsResolve, SkSurface* surface,
                     int node);

}  // namespace peach_image_paint

// the walk keeps `record` as the slot's image leaf (walk.cpp)
void peach_scene_store_image(int slot, peach_image_paint::Record&& record);

#endif
