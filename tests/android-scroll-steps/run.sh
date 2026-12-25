#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-scroll-steps
host=source/packages/peach-engine/core-abi/android
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

if [ "$(grep -c 'scrollSteps.goesOn(this)' "$host/PeachMount.java")" != 2 ]; then
  printf '%s\n' "A scroll view coasts as Android draws it, after the frame placed what follows the scroll." >&2
  exit 1
fi
if ! grep -q 'return mount.scrollSteps.step()' "$host/PeachActivity.java"; then
  printf '%s\n' "One's frame does not hear that a coast goes on, and a frame asked for within its turn is taken for that one." >&2
  exit 1
fi

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/ScrollStepsCheck.java" "$host/PeachScrollSteps.java"
java -cp "$work" dev.peach.core.ScrollStepsCheck
