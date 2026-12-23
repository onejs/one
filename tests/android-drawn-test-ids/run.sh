#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
android=source/packages/peach-engine/core-abi/android
tests=tests/android-drawn-test-ids
jdk=${JAVA_HOME:-$(dirname -- "$(dirname -- "$(readlink -f -- "$(command -v javac)")")")}
work=$(mktemp -d "$tests/.work.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -shared -fPIC -I"$jdk/include" -I"$jdk/include/$(uname | tr '[:upper:]' '[:lower:]')" \
  -o "$work/core" "$tests/Core.cpp"
javac -Xlint:all,-options --release 17 -encoding UTF-8 -d "$work" \
  $(find "$tests/stubs" -name '*.java') "$tests/DrawnTestIdsCheck.java" "$android/PeachDrawnAccessibility.java"
java -cp "$work" dev.peach.core.DrawnTestIdsCheck "$PWD/$work/core"
