#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
android=source/packages/peach-engine/core-abi/android
tests=tests/android-scroll-content
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/ScrollContentCheck.java" \
  "$android/PeachScrollContent.java" "$android/PeachEdgeFade.java" "$android/PeachContainerRecord.java"
java -cp "$work" dev.peach.core.ScrollContentCheck
