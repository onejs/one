#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
android=source/packages/peach-engine/core-abi/android
tests=tests/android-scroll-to-top
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

javac -d "$work" "$tests"/stubs/android/*/*.java "$tests"/stubs/dev/peach/core/*.java \
  "$android/PeachScrollToTop.java" "$tests/ScrollToTopCheck.java"
java -cp "$work" dev.peach.core.ScrollToTopCheck
