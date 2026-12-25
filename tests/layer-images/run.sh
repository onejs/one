#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=$PWD/tests/layer-images
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

sdk=$(xcrun --sdk macosx --show-sdk-path)
xcrun clang++ -target "$(uname -m)-apple-ios18.0-macabi" -isysroot "$sdk" -iframework "$sdk/System/iOSSupport/System/Library/Frameworks" \
  -std=c++20 -fobjc-arc -Isource/packages/peach-engine "$tests/LayerImagesCheck.mm" \
  -framework Foundation -framework UIKit -framework QuartzCore -framework CoreGraphics -o "$work/layer-images"
"$work/layer-images"
