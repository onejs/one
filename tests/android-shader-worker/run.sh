#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-shader-worker
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -pthread -o "$work/shader-mailbox" "$tests/ShaderMailboxCheck.cpp"
"$work/shader-mailbox"
