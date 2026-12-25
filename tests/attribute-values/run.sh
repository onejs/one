#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/attribute-values
style=source/packages/peach-engine/native/core/style
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -g -fsanitize=address -o "$work/values" "$tests/ValuesCheck.cpp" \
  "$style"/cascade/*.cpp "$style/color_parse.cpp" "$style/box_shadow.cpp"
"$work/values"
