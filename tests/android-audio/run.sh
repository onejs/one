#!/bin/sh
set -eu

repo=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-"$HOME/Library/Android/sdk"}}
android_jar="$sdk/platforms/android-35/android.jar"
if [ ! -f "$android_jar" ]; then
  printf '%s\n' "Android API 35 platform not found at $android_jar" >&2
  exit 1
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/one-android-audio.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
mkdir -p "$work/host" "$work/test"

javac -cp "$android_jar" -d "$work/host" \
  "$repo/source/packages/peach-engine/core-abi/android/PeachAudio.java" \
  "$repo/source/packages/peach-engine/core-abi/android/PeachForegroundService.java"
javac -cp "$work/host:$android_jar" -d "$work/test" \
  "$repo/tests/android-audio/stubs/android/app/Activity.java" \
  "$repo/tests/android-audio/stubs/android/content/Context.java" \
  "$repo/tests/android-audio/stubs/android/media/AudioAttributes.java" \
  "$repo/tests/android-audio/stubs/android/media/MediaPlayer.java" \
  "$repo/tests/android-audio/stubs/android/net/Uri.java" \
  "$repo/tests/android-audio/stubs/android/os/Handler.java" \
  "$repo/tests/android-audio/stubs/org/json/JSONObject.java" \
  "$repo/tests/android-audio/AudioFailureCheck.java"
java -cp "$work/test:$work/host:$android_jar" dev.peach.core.AudioFailureCheck
