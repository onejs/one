#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=$PWD/tests/scaled-corners
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
case $(uname) in Darwin) unused=-dead_strip ;; *) unused=--gc-sections ;; esac

cd source/packages/peach-engine/skia
for part in core/SkRRect core/SkRect core/SkPoint core/SkMatrix core/SkPath core/SkPathBuilder core/SkPathData core/SkPathIter \
  core/SkPathPriv core/SkPathRaw core/SkPathRawShapes core/SkGeometry core/SkEdgeClipper core/SkLineClipper core/SkCubicClipper \
  core/SkBezierCurves core/SkCubics core/SkQuads core/SkFloatingPoint core/SkSafeMath core/SkContainers core/SkMalloc \
  core/SkString core/SkStringUtils core/SkIDChangeListener core/SkSemaphore core/SkLog utils/SkLogHandler \
  ports/SkLog_stdio ports/SkMemory_malloc; do
  "${CXX:-c++}" -std=c++20 -w -DNDEBUG -DSK_RELEASE -ffunction-sections -fdata-sections -I . -c "src/$part.cpp" -o "$work/${part##*/}.o" &
done
"${CXX:-c++}" -std=c++20 -w -DNDEBUG -DSK_RELEASE -I . -c "$tests/CornersCheck.cpp" -o "$work/check.o"
wait
"${CXX:-c++}" "-Wl,$unused" "$work"/*.o -o "$work/corners"
"$work/corners"
