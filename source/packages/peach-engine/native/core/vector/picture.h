#pragma once
#include "../services/service_value.h"
#include "include/core/SkPath.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRect.h"
#include <cstdint>
#include <cstddef>
#include <optional>
#include <vector>
class SkCanvas;
struct peach_polyline;
void peachDrawVector(SkCanvas* canvas, const double* words, size_t count, double width, double height);
bool peachDrawVectorShader(SkCanvas* canvas, const double* args);
std::optional<SkPath> peachVectorBasicClip(const double* args);
sk_sp<SkPicture> peachVectorPicture(const uint8_t* bytes, size_t length, double width, double height,
                                  bool useViewportClip);
sk_sp<SkPicture> peachPolylinePicture(const peach_polyline& line);
// the boxes a drawing's ink fills, or its one bounding box when they are more than `limit`.
std::vector<SkRect> peachPictureInk(const SkPicture& picture, size_t limit);
peach::services::Value peachCaptureVectorPaths(const SkPicture& picture, double width, double height);
