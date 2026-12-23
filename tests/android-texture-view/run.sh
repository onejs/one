#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
work=$(mktemp -d tests/android-texture-view/.work.XXXXXX)
trap 'rm -rf "$work"' EXIT HUP INT TERM

javac -d "$work" \
  tests/android-texture-view/stubs/android/*/*.java \
  source/packages/peach-engine/core-abi/android/PeachTextureView.java \
  tests/android-texture-view/TextureFrameCheck.java
java -cp "$work" dev.peach.core.TextureFrameCheck
