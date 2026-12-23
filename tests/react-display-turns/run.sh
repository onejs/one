#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
tests=tests/react-display-turns
hosts=source/packages/peach-engine/core-abi
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

for host in android/PeachRuntime.cpp ios/PeachReactViewController.mm macos/host.mm; do
  if ! grep -q 'schedulerFrameClock *=' "$hosts/$host"; then
    printf '%s\n' "$host gives react's scheduler no frame clock, so a render holds up the display's frames." >&2
    exit 1
  fi
done

"${CXX:-c++}" -std=c++20 -I "$tests" -I "$hosts/linux" -o "$work/turns" "$tests/TurnsCheck.cpp" "$hosts/native/PeachHostLoop.cpp"
"$work/turns"
