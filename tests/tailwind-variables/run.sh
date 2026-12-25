#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/tailwind-variables
style=source/packages/peach-engine/native/core/style
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

bun "$tests/compile.ts" "$work"
"${CXX:-c++}" -std=c++20 -g -o "$work/variables" "$tests/VariablesCheck.cpp" \
  "$style"/cascade/*.cpp "$style/color_parse.cpp" "$style/box_shadow.cpp"
"$work/variables" "$work"
