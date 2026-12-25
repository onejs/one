#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-late-frames
host=source/packages/peach-engine/core-abi/android
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/LateFramesCheck.java" \
  "$host/PeachFrameLoop.java" "$host/PeachDisplayLink.java"
java -cp "$work" dev.peach.core.LateFramesCheck
