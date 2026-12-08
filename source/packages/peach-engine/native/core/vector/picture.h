#pragma once
#include "../services/service_value.h"
#include "include/core/SkPath.h"
#include "include/core/SkPicture.h"
#include <cstdint>
#include <cstddef>
#include <optional>
class SkCanvas;
struct peach_polyline;
void peachDrawVector(SkCanvas* canvas, const double* words, size_t count, double width, double height);
bool peachDrawVectorShader(SkCanvas* canvas, const double* args);
std::optional<SkPath> peachVectorBasicClip(const double* args);
sk_sp<SkPicture> peachVectorPicture(const uint8_t* bytes, size_t length, double width, double height,
                                  bool useViewportClip);
sk_sp<SkPicture> peachPolylinePicture(const peach_polyline& line);
peach::services::Value peachCaptureVectorPaths(const SkPicture& picture, double width, double height);
