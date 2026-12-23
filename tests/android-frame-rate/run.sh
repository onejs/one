#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-frame-rate
host=source/packages/peach-engine/core-abi/android
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

if ! grep -q 'windowRate().moved()' "$host/PeachActivity.java"; then
  printf '%s\n' "PeachActivity asks for no frame rate, so what begins to move may stay at 60 Hz." >&2
  exit 1
fi

javac -Xlint:all,-options,-deprecation --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/FrameRateCheck.java" \
  "$host/PeachWindowRate.java"
java -cp "$work" dev.peach.core.FrameRateCheck
