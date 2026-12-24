#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/frame-updates
hosts=source/packages/peach-engine/core-abi
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -I "$tests" -I "$hosts/linux" -o "$work/frames" "$tests/FramesCheck.cpp" "$hosts/native/PeachHostLoop.cpp"
"$work/frames"
