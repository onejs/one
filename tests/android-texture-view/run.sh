#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-texture-view
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

javac -Xlint:all,-options,-deprecation --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/StillPictureCheck.java" \
  source/packages/peach-engine/core-abi/android/PeachTextureView.java
java -cp "$work" dev.peach.core.StillPictureCheck
