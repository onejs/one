import { resolveSiteOrigin, SITE_CONFIG } from '~/features/siteConfig'
import { renderPowerShellInstallScript } from './installPowerShell'

function cliOriginFor(origin: string) {
  return SITE_CONFIG.mode === 'preview' && origin === SITE_CONFIG.defaultOrigin
    ? origin + '/one-cli'
    : SITE_CONFIG.cliOrigin
}

function renderInstallScript(origin: string) {
  const defaultChannel = SITE_CONFIG.releaseChannel
  const defaultCliOrigin = cliOriginFor(origin)
  return `#!/bin/sh
set -eu

# One standalone binary installer
#
# Installs the standalone \`one\` executable without Node, Bun, npm, or sudo.
#
# Inspect without running:
#   curl -fsSL ${origin}/install.sh | less
#
# Install:
#   curl -fsSL ${origin}/install.sh | sh
#
# Options:
#   ONE_VERSION="<version>"   install a specific version
#   ONE_CHANNEL="${defaultChannel}"     channel to track (preview or latest)
#   ONE_CLI_PREFIX=...        choose the user-writable prefix (default: ~/.local)
#   ONE_NO_MODIFY_PATH=1      do not update your shell profile

ORIGINAL_PATH="$PATH"
ONE_CHANNEL="\${ONE_CHANNEL:-${defaultChannel}}"
ONE_VERSION="\${ONE_VERSION:-latest}"
CLI_PREFIX="\${ONE_CLI_PREFIX:-$HOME/.local}"
CLI="$CLI_PREFIX/bin/one"
RELEASE_ORIGIN="\${ONE_CLI_ORIGIN:-${defaultCliOrigin}}"

say() {
  printf '%s\\n' "$*"
}

fail() {
  printf 'error: %s\\n' "$*" >&2
  exit 1
}

command_exists() {
  command -v "$1" >/dev/null 2>&1
}

fetch() {
  attempt=1
  until curl -fsSL -C - --connect-timeout 15 --speed-limit 51200 --speed-time 20 "$@"; do
    [ "$attempt" -ge 3 ] && return 1
    attempt=$((attempt + 1))
    sleep 2
  done
}

command_exists curl || fail "curl is required to install one"

case "$(uname -s)" in
  Darwin)
    PLATFORM="darwin"
    PLATFORM_LABEL="macOS"
    ;;
  Linux)
    PLATFORM="linux"
    PLATFORM_LABEL="Linux"
    ;;
  *)
    fail "this installer currently supports macOS and Linux"
    ;;
esac

case "$(uname -m)" in
  arm64 | aarch64)
    ARCH="arm64"
    ;;
  x86_64 | amd64)
    ARCH="x64"
    ;;
  *)
    fail "one does not support this processor architecture"
    ;;
esac

if [ "$PLATFORM" = "darwin" ] && [ "$ARCH" != "arm64" ]; then
  fail "one on macOS currently supports Apple Silicon (arm64)"
fi

if [ "$ONE_VERSION" = "latest" ]; then
  ONE_VERSION="$(curl -fsSL "$RELEASE_ORIGIN/channels/$ONE_CHANNEL")" ||
    fail "could not download $RELEASE_ORIGIN/channels/$ONE_CHANNEL (your network may be blocking it)"
fi

printf '%s' "$ONE_VERSION" | grep -Eq '^[0-9]+\\.[0-9]+\\.[0-9]+(-[0-9A-Za-z.-]+)?$' ||
  fail "ONE_VERSION must be 'latest' or a semantic version (got $ONE_VERSION)"

ARTIFACT="one-$PLATFORM-$ARCH"
ARTIFACT_URL="$RELEASE_ORIGIN/$ONE_VERSION/$ARTIFACT"
TMP_DIR="$(mktemp -d "\${TMPDIR:-/tmp}/one-install.XXXXXX")"
TMP_BIN="$TMP_DIR/one"
TMP_SHA="$TMP_DIR/one.sha256"
cleanup() {
  rm -rf "$TMP_DIR"
}
trap cleanup EXIT HUP INT TERM

say ""
say "one installer"
say ""
say "  platform: $PLATFORM_LABEL $ARCH"
say "  version:  $ONE_VERSION"
say "  command:  $CLI"
say ""
say "Downloading the standalone one executable..."
fetch "$ARTIFACT_URL" -o "$TMP_BIN" || fail "could not download $ARTIFACT"
fetch "$ARTIFACT_URL.sha256" -o "$TMP_SHA" || fail "could not download checksum"

EXPECTED_SHA="$(tr -d '[:space:]' <"$TMP_SHA")"
printf '%s' "$EXPECTED_SHA" | grep -Eq '^[a-f0-9]{64}$' || fail "invalid checksum"
if [ "$PLATFORM" = "darwin" ]; then
  ACTUAL_SHA="$(shasum -a 256 "$TMP_BIN" | awk '{print $1}')"
else
  ACTUAL_SHA="$(sha256sum "$TMP_BIN" | awk '{print $1}')"
fi
[ "$ACTUAL_SHA" = "$EXPECTED_SHA" ] || fail "downloaded executable failed checksum verification"

chmod 755 "$TMP_BIN"
VERSION_OUTPUT="$("$TMP_BIN" --version 2>/dev/null)" ||
  fail "downloaded one executable failed to start"
[ "$VERSION_OUTPUT" = "one v$ONE_VERSION" ] ||
  fail "expected 'one v$ONE_VERSION', got '$VERSION_OUTPUT'"

mkdir -p "$CLI_PREFIX/bin"
mv -f "$TMP_BIN" "$CLI"

ON_PATH=0
case ":$ORIGINAL_PATH:" in
  *":$CLI_PREFIX/bin:"*) ON_PATH=1 ;;
esac
LINE="export PATH=\\"$CLI_PREFIX/bin:\\$PATH\\""
if [ "$ON_PATH" = 0 ] && [ "\${ONE_NO_MODIFY_PATH:-0}" != "1" ]; then
  case "\${SHELL:-}" in
    */zsh) PROFILE="$HOME/.zshrc" ;;
    */bash) PROFILE="$HOME/.bashrc" ;;
    *) PROFILE="$HOME/.profile" ;;
  esac
  if [ ! -f "$PROFILE" ] || ! grep -Fq "$CLI_PREFIX/bin" "$PROFILE"; then
    printf '\\n# One CLI\\n%s\\n' "$LINE" >>"$PROFILE"
    say "Added $CLI_PREFIX/bin to PATH in $PROFILE"
  fi
fi

say ""
say "Installed $VERSION_OUTPUT at $CLI"
say ""
say "Next steps:"
if [ "$ON_PATH" = 0 ]; then
  say "  $LINE"
fi
say "  one create my-app && cd my-app && one dev"
say "  one upgrade          # update to the latest release"
say "  Agent skill:         ${origin}/skill.md"
say ""
`
}

export function installScriptResponse(request: Request) {
  const origin = resolveSiteOrigin(request)
  return new Response(renderInstallScript(origin), {
    headers: {
      'Content-Type': 'text/x-shellscript; charset=utf-8',
      'Cache-Control': 'public, max-age=60',
      Vary: 'User-Agent, Accept',
    },
  })
}

export function installPowerShellResponse(request: Request) {
  const origin = resolveSiteOrigin(request)
  const script = renderPowerShellInstallScript({
    origin,
    cliOrigin: cliOriginFor(origin),
    channel: SITE_CONFIG.releaseChannel,
  })
  return new Response(script, {
    headers: {
      'Content-Type': 'text/plain; charset=utf-8',
      'Cache-Control': 'public, max-age=60',
    },
  })
}
