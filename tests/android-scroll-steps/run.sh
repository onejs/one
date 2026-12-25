#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-scroll-steps
host=source/packages/peach-engine/core-abi/android
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

if [ "$(grep -c 'scrollSteps.goesOn(this)' "$host/PeachMount.java")" != 2 ] ||
  [ "$(grep -A1 'super.postInvalidateOnAnimation();' "$host/PeachReactActivity.java" | grep -c 'scrollGoesOn(this)')" != 2 ]; then
  printf '%s\n' "A scroll view coasts as Android draws it, after the frame placed what follows the scroll." >&2
  exit 1
fi
if [ "$(grep -c 'if (!drag.drawing) scrollSteps.goesOn(this)' "$host/PeachMount.java")" != 2 ] ||
  [ "$(grep -c 'if (!drawing) scrollGoesOn(this)' "$host/PeachReactActivity.java")" != 2 ] ||
  [ "$(grep -A1 'drawing = true;' "$host/PeachMount.java" | grep -c 'super.draw(canvas);')" != 2 ] ||
  [ "$(grep -A1 'drawing = true;' "$host/PeachReactActivity.java" | grep -c 'super.draw(canvas);')" != 2 ]; then
  printf '%s\n' "A scroll view held past its edge asks for a frame of One's at every refresh, and shows nothing new." >&2
  exit 1
fi
if [ "$(grep -c 'once.now()' "$host/PeachMount.java")" != 2 ] ||
  [ "$(grep -c 'once.now()' "$host/PeachReactActivity.java")" != 2 ]; then
  printf '%s\n' "A scroll view steps again as Android draws it, which moves it on from what the frame placed." >&2
  exit 1
fi
if ! grep -A3 'final void glideGoesOn(View scroll)' "$host/PeachActivity.java" | grep -q 'frames.schedule(0)' ||
  [ "$(grep -c 'getFlingAnimator().isRunning()) glideGoesOn(this)' "$host/PeachReactActivity.java")" != 2 ] ||
  [ "$(grep -A1 'super.startFlingAnimator(start, end);' "$host/PeachReactActivity.java" | grep -c 'invalidate();')" != 2 ]; then
  printf '%s\n' "One's frame runs ahead of the animator that glides a scroll view to a page." >&2
  exit 1
fi
if ! grep -q 'return mount.scrollSteps.step()' "$host/PeachActivity.java"; then
  printf '%s\n' "One's frame does not hear that a coast goes on, and a frame asked for within its turn is taken for that one." >&2
  exit 1
fi

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/ScrollStepsCheck.java" "$host/PeachScrollSteps.java"
java -cp "$work" dev.peach.core.ScrollStepsCheck
