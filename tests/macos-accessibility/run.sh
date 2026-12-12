#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
test_binary=$(mktemp "${TMPDIR:-/tmp}/one-macos-role.XXXXXX")
trap 'rm -f "$test_binary"' EXIT
xcrun clang++ -std=c++17 -fobjc-arc -framework AppKit "$here/RoleCheck.mm" -o "$test_binary"
"$test_binary"
