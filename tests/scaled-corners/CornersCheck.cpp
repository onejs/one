#include "include/core/SkMatrix.h"
#include "include/core/SkRRect.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace {

void require(bool holds, const char* what, int at) {
  if (holds) return;
  std::fprintf(stderr, "box %d: %s\n", at, what);
  std::exit(1);
}

bool near(float a, float b) { return std::fabs(a - b) <= 1e-3f; }

// a box with equal corners keeps them equal wherever it goes, or its shadow and its clip take the slow way
void equalCorners() {
  std::mt19937 random(1);
  std::uniform_real_distribution<float> place(-2000, 2000), size(40, 900), radius(1, 19), scale(0.2f, 4);
  for (int at = 0; at < 100000; ++at) {
    const auto rect = SkRect::MakeXYWH(place(random), place(random), size(random), size(random));
    const SkVector corner = {radius(random), radius(random)};
    const float x = scale(random) * (at & 1 ? -1 : 1), y = scale(random) * (at & 2 ? -1 : 1);
    SkMatrix matrix = SkMatrix::ScaleTranslate(x, y, place(random), place(random));
    const bool turned = at & 4;
    if (turned) matrix.preRotate(90);
    const auto box = SkRRect::MakeRectXY(rect, corner.fX, corner.fY).transform(matrix);
    require(box.has_value(), "it was not carried over", at);
    require(box->isSimple(), "its corners are no longer equal", at);
    require(box->rect() == matrix.mapRect(rect), "it stands elsewhere", at);
    const auto radii = box->radii(SkRRect::kUpperLeft_Corner);
    require(near(radii.fX, (turned ? corner.fY : corner.fX) * std::fabs(x)), "its corners have another width", at);
    require(near(radii.fY, (turned ? corner.fX : corner.fY) * std::fabs(y)), "its corners have another height", at);
  }
}

// corners that differ stay where they were, mirrored with their box
void otherCorners() {
  SkRRect box;
  const SkVector radii[] = {{1, 2}, {3, 4}, {5, 6}, {7, 8}};
  box.setRectRadii(SkRect::MakeXYWH(10, 20, 100, 80), radii);
  const auto grown = box.transform(SkMatrix::ScaleTranslate(2, 2, 0.5f, 0.25f));
  const auto mirrored = box.transform(SkMatrix::Scale(-2, 2));
  require(grown && mirrored, "it was not carried over", 0);
  const SkRRect::Corner across[] = {SkRRect::kUpperRight_Corner, SkRRect::kUpperLeft_Corner, SkRRect::kLowerLeft_Corner, SkRRect::kLowerRight_Corner};
  for (int at = 0; at < 4; ++at) {
    const auto corner = SkRRect::Corner(at);
    require(near(grown->radii(corner).fX, 2 * radii[at].fX) && near(grown->radii(corner).fY, 2 * radii[at].fY), "a corner changed its place", at);
    require(near(mirrored->radii(across[at]).fX, 2 * radii[at].fX) && near(mirrored->radii(across[at]).fY, 2 * radii[at].fY), "a corner was not mirrored", at);
  }
}

}  // namespace

int main() {
  equalCorners();
  otherCorners();
  std::puts("rounded boxes keep their corners equal as they move, scale, mirror and turn");
}
