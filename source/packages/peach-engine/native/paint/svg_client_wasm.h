#pragma once

#include <string_view>
#include "../core/host_import.h"
#ifndef PEACH_CORE_ABI
#include "../image/image_frames.h"
#endif

extern "C" int peach_paint_build_svg(int, double, double, double, double, double, double,
                                     int, double, double, double, double, double, double);
extern "C" int peach_svg_draw(double, double, int, double, double, double, double, int,
                              double, double, double);
extern "C" void peach_svg_dispose_surface(double);

#ifndef PEACH_GUEST
#ifndef PEACH_CORE_ABI
#include "../image/image_paint_host.h"
#endif
#endif

namespace peach_svg {

namespace geo {
int pointInFill(int, double, double);
int pointInStroke(int, double, double);
double totalLength(int);
void pointAtLength(int, double, double*);
int boundingBox(int, int, double*);
int transformMatrix(int, double*);
}  // namespace geo

#ifndef PEACH_GUEST
inline bool bindGuestImage(int slot) {
#ifndef PEACH_CORE_ABI
  return peach_image::bindEmbeddedImage(slot);
#else
  (void)slot;
  return false;
#endif
}
inline void guestImageDrawn(int slot, int result) {
#ifndef PEACH_CORE_ABI
  if (peach_image::isAuditActive()) peach_image::finishEmbeddedImage(slot, result);
#else
  (void)slot;
  (void)result;
#endif
}

#endif

enum class Geometry { length, fill, stroke, matrix, bounds, point };

// one svg geometry query as a record of seven doubles: [0] is 1 when the node
// answers (0 is null for matrix and bounds), the rest the answer.
//   length: [1] length. fill and stroke: [1] 1 when the point is inside.
//   matrix: [1..6] a b c d e f. bounds: [1..4] x y width height.
//   point: [1..2] x y.
// x and y are the point for fill and stroke, the distance in x for point;
// flags carry bounds options: 1 fill, 2 stroke, 4 clipped.
inline const double* queryGeometry(Geometry query, int slot, double x, double y, int flags) {
  static thread_local double record[7];
  double output[6]{};
  record[0] = 1;
  for (int i = 1; i < 7; ++i) record[i] = 0;
  switch (query) {
    case Geometry::length:
      record[1] = geo::totalLength(slot);
      return record;
    case Geometry::fill:
      record[1] = geo::pointInFill(slot, x, y) == 1;
      return record;
    case Geometry::stroke:
      record[1] = geo::pointInStroke(slot, x, y) == 1;
      return record;
    case Geometry::matrix:
      if (!geo::transformMatrix(slot, output)) {
        record[0] = 0;
        return record;
      }
      for (int i = 0; i < 6; ++i) record[1 + i] = output[i];
      return record;
    case Geometry::bounds:
      if (!geo::boundingBox(slot, flags, output)) {
        record[0] = 0;
        return record;
      }
      for (int i = 0; i < 4; ++i) record[1 + i] = output[i];
      return record;
    case Geometry::point:
      geo::pointAtLength(slot, x, output);
      record[1] = output[0];
      record[2] = output[1];
      return record;
  }
  return record;
}

}
