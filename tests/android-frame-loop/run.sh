#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
android=source/packages/peach-engine/core-abi/android
tests=tests/android-frame-loop
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

if grep -rln 'Choreographer' "$android" --include='*.java' --include='*.kt' | grep -v '/PeachFrameLoop\.java$'; then
  printf '%s\n' 'Ask PeachFrameLoop for a frame: Choreographer goes on calling an app nobody sees.' >&2
  exit 1
fi

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" "$tests"/stubs/android/*/*.java "$android/PeachFrameLoop.java" "$tests/FrameLoopCheck.java"
java -cp "$work" dev.peach.core.FrameLoopCheck
