#!/usr/bin/env bash
#
# builds the headless recipe's skia libraries into <root>, the source-keyed tree
# wasmSkia.ts names. it runs once per key under the tree's lock; a finished tree
# is never rebuilt, so no other tree's build can change what a link reads.

set -euo pipefail

ROOT=${1:?usage: prepare-wasm.sh <root>}
MODE=${2:-}
if [[ -n "${MODE}" && "${MODE}" != --headers-only ]]; then
  echo "usage: prepare-wasm.sh <root> [--headers-only]" >&2
  exit 2
fi
ENGINE_ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SKIA_BASE=$HOME/builders/skia
READY=${ROOT}/libs-ready

mkdir -p "${ROOT}"
exec 9>>"${ROOT}.lock"
perl -e 'open(my $f, ">&=", 9) or die $!; flock($f, 2) or die $!'
# a finished tree still reads the base checkout's externals through its link, so a link
# left dangling when that checkout moved sends the tree through skia-variant-tree.sh again
if [[ -f "${READY}" && -f "${ROOT}/out/libskia.a" && -e "${ROOT}/skia/third_party/externals" ]]; then exit 0; fi

skia_input_probe=$(node "${ENGINE_ROOT}/scripts/canvaskit-preflight.ts" "${ENGINE_ROOT}" --builder-probe=headless)
bash -c "$skia_input_probe"

SKIA=${ROOT}/skia
SKIA_SOURCE=${ENGINE_ROOT}/skia
source "${ENGINE_ROOT}/scripts/skia-variant-tree.sh"

if [[ "${MODE}" == --headers-only ]]; then
  exit 0
fi

# the closure links Skia's libraries directly, so the CanvasKit module is not built.
# Skia includes a few engine headers through this link
(
  rm -f "${SKIA}/modules/canvaskit/peach"
  ln -sfn "${ENGINE_ROOT}/native" "${SKIA}/modules/canvaskit/peach"
  trap 'rm -f "${SKIA}/modules/canvaskit/peach"' EXIT
  cd "${SKIA}"
  cores=${TM_EXEC_CPU_CORES:-${CONTRAST_HEAVY_CPU_CORES:-8}}
  JOBS="${cores}" BUILD_DIR="${ROOT}/out" bash modules/canvaskit/compile.sh cpu no_canvas no_embedded_font no_alias_font closure_sksl_size libs_only
)
touch "${READY}"
