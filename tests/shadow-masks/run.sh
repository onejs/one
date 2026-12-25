#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=$PWD/tests/shadow-masks
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

cd source/packages/peach-engine/skia
# a header beside the mask's keeps skia paths in a table.
for part in core/SkRect core/SkPoint core/SkMatrix core/SkRRect core/SkPath core/SkPathBuilder core/SkPathData core/SkPathIter \
  core/SkPathPriv core/SkPathRaw core/SkPathRawShapes core/SkGeometry core/SkEdgeClipper core/SkLineClipper core/SkCubicClipper \
  core/SkBezierCurves core/SkCubics core/SkQuads core/SkFloatingPoint core/SkSafeMath core/SkContainers core/SkMalloc \
  core/SkString core/SkStringUtils core/SkIDChangeListener core/SkSemaphore core/SkLog utils/SkLogHandler \
  ports/SkLog_stdio ports/SkMemory_malloc; do
  xcrun clang++ -std=c++20 -w -DNDEBUG -DSK_RELEASE -I . -c "src/$part.cpp" -o "$work/${part##*/}.o" &
done
xcrun clang++ -std=c++20 -fobjc-arc -w -DNDEBUG -DSK_RELEASE -I . -I .. -c "$tests/ShadowMaskCheck.mm" -o "$work/check.o"
wait
xcrun clang++ -Wl,-dead_strip "$work"/*.o -framework Foundation -framework QuartzCore -framework CoreGraphics -framework Metal -o "$work/shadow-masks"
"$work/shadow-masks"
