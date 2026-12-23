#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-motion-clock
hosts=source/packages/peach-engine/core-abi
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

if ! grep -q 'services.motion_ms *=' "$hosts/android/PeachRuntime.cpp"; then
  printf '%s\n' "The Android host gives the core no motion clock, so motion jumps where the display changes its rate." >&2
  exit 1
fi

"${CXX:-c++}" -std=c++20 -DPEACH_HOST_NO_JS=1 -I "$tests" -o "$work/motion" "$tests/MotionCheck.cpp" "$hosts/native/PeachHostLoop.cpp"
"$work/motion"

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/DisplayLinkCheck.java" "$tests/FrameLoopCheck.java" \
  "$hosts/android/PeachDisplayLink.java" "$hosts/android/PeachFrameLoop.java"
java -cp "$work" dev.peach.core.DisplayLinkCheck
java -cp "$work" dev.peach.core.FrameLoopCheck
