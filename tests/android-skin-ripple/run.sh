#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
android=source/packages/peach-engine/core-abi/android
tests=tests/android-skin-ripple
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/SkinRippleCheck.java" \
  "$android/PeachTextureView.java" "$android/PeachFrameLoop.java" "$android/PeachSkinRipple.java"
java -cp "$work" dev.peach.core.SkinRippleCheck
