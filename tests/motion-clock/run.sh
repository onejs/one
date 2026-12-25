#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/motion-clock
engine=source/packages/peach-engine
core=$engine/native/core
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -g -I "$engine" -I "$engine/skia" -o "$work/clock" "$tests/ClockCheck.cpp" \
  "$core/css/css_animation.cpp" "$core/css/css_transition.cpp" "$core/css/css_motion_events.cpp" \
  "$core/css/css_transform_motion.cpp" "$core/host_now.cpp" "$engine/native/animation/motion.cpp" \
  "$core"/style/cascade/*.cpp "$core/style/color_parse.cpp" "$core/style/box_shadow.cpp"
"$work/clock"
bun test "./$tests/finished.test.ts"
