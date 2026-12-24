#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/image-swap
engine=source/packages/peach-engine
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -g -fsanitize=address -I "$engine/native/core" -o "$work/swap" "$tests/SwapCheck.cpp" \
  "$engine/native/core/resources.cpp"
"$work/swap"
