#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/frame-loop-scroll
native=source/packages/peach-engine/core-abi/native
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -Wall -Wextra -DPEACH_HOST_NO_JS=1 -I "$tests/stubs" -I "$native" \
  "$tests/FrameLoopScrollCheck.cpp" "$native/PeachHostLoop.cpp" -o "$work/check"
"$work/check"
