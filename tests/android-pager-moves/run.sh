#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/android-pager-moves
host=source/packages/peach-engine/core-abi/android
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

if ! grep -A2 'private void scroll(int position, float offset)' "$host/PeachPager.java" | grep -q 'if (followed) activity.containerMoved();'; then
  printf '%s\n' "The page hears of a pager's move once the frame that shows it is over." >&2
  exit 1
fi
if ! grep -A1 'computeScroll()' "$host/PeachPager.java" | grep -q 'if (followed && .*SCROLL_STATE_SETTLING) activity.glideGoesOn(this)' ||
  ! grep -A2 'name = "settling";' "$host/PeachPager.java" | grep -q 'if (followed) invalidate();'; then
  printf '%s\n' "One's frame runs ahead of the step that settles a pager on its page." >&2
  exit 1
fi

javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/PagerMovesCheck.java" \
  "$host/PeachScrollSteps.java" "$host/PeachContainerEvents.java"
java -cp "$work" dev.peach.core.PagerMovesCheck
