# Android audio host JVM check

Run `tests/android-audio/run.sh` with a JDK and the Android API 35 SDK platform installed. Set `ANDROID_HOME` or `ANDROID_SDK_ROOT` if the SDK is not at `~/Library/Android/sdk`.

The check compiles the actual `PeachAudio` host and runs its delayed player-start callback against small JVM stubs. It checks that a thrown start failure appears in player status, pauses the player, and does not affect the successful-start case. The stubs cannot verify Android audio, focus, device behavior, or the Kotlin compatibility host; use an Android device or emulator for those.
