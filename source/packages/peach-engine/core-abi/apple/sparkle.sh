# pinned Sparkle distribution shared by local host builds and CI.
SPARKLE="${SPARKLE:-$BUILD_ROOT/peach-desktop-native/sparkle-2.10.0}"
if [[ ! -d "$SPARKLE/Sparkle.framework" || ! -x "$SPARKLE/bin/sign_update" ]]; then
  mkdir -p "$SPARKLE"
  curl --fail --location --silent --show-error \
    'https://github.com/sparkle-project/Sparkle/releases/download/2.10.0/Sparkle-2.10.0.tar.xz' -o "$SPARKLE/Sparkle.tar.xz"
  printf '%s  %s\n' c2bf58aa8387266ac179357b1415d6f2635f044da8be41042af32425dae6da0c "$SPARKLE/Sparkle.tar.xz" | shasum -a 256 -c -
  tar -xJf "$SPARKLE/Sparkle.tar.xz" -C "$SPARKLE" ./Sparkle.framework ./bin/sign_update
fi
