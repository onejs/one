#!/usr/bin/env bash
set -euo pipefail

ROOT=${1:?usage: prepare-native-source.sh <root> [dawn-patch]}
DAWN_PATCH=${2:-}
ENGINE_ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SKIA_BASE=$HOME/builders/skia
SKIA=${ROOT}/skia
SKIA_SOURCE=${ENGINE_ROOT}/skia

mkdir -p "${ROOT}/tmp"
exec 9>>"${ROOT}.lock"
perl -e 'open(my $f, ">&=", 9) or die $!; flock($f, 2) or die $!'

# the path from directory $2 to $1, so links survive builders/ moving to another home or host
relative_path() {
  perl -MCwd=realpath -MFile::Spec -e 'print File::Spec->abs2rel(realpath($ARGV[0]), realpath($ARGV[1]))' "$1" "$2"
}

icu_data="${SKIA}/third_party/externals/icu/flutter/icudtl.dat"
if [[ ! -f "${ROOT}/source-ready" || ! -f "${SKIA}/bin/gn" || ! -s "${icu_data}" ]]; then
  skia_input_probe=$(node "${ENGINE_ROOT}/scripts/canvaskit-preflight.ts" "${ENGINE_ROOT}" --builder-probe=graphite)
  bash -c "$skia_input_probe"
  source "${ENGINE_ROOT}/scripts/skia-variant-tree.sh"
  "${SKIA}/bin/fetch-gn"
fi
if [[ -n "${DAWN_PATCH}" ]]; then (
  shopt -s dotglob nullglob
  EXTERNALS=${SKIA}/third_party/externals
  BASE_EXTERNALS=${SKIA_BASE}/third_party/externals
  if [[ -L "${EXTERNALS}" ]]; then unlink "${EXTERNALS}"; fi
  mkdir -p "${EXTERNALS}"
  shared=$(relative_path "${BASE_EXTERNALS}" "${EXTERNALS}")
  for dep in "${BASE_EXTERNALS}"/*; do
    name=${dep##*/}
    # a link left dangling when SKIA_BASE moved is relinked
    if [[ "${name}" != dawn && ! -e "${EXTERNALS}/${name}" ]]; then
      ln -sfn "${shared}/${name}" "${EXTERNALS}/${name}"
    fi
  done
  for module in $(sed -n 's#^+++ b/##p' "${DAWN_PATCH}"); do
    base=${BASE_EXTERNALS}/dawn
    overlay=${EXTERNALS}/dawn
    path=${module}
    # keep Dawn's source and external dependencies shared except for the patched files
    while :; do
      child=${path%%/*}
      mkdir -p "${overlay}"
      shared=$(relative_path "${base}" "${overlay}")
      for dep in "${base}"/*; do
        name=${dep##*/}
        if [[ "${name}" != "${child}" && ! -e "${overlay}/${name}" ]]; then
          ln -sfn "${shared}/${name}" "${overlay}/${name}"
        fi
      done
      if [[ "${path}" != */* ]]; then break; fi
      base=${base}/${child}
      overlay=${overlay}/${child}
      path=${path#*/}
    done
    # a file patched after the first is still a link here
    if [[ -L "${overlay}/${path}" ]]; then unlink "${overlay}/${path}"; fi
    if [[ ! -f "${overlay}/${path}" ]]; then cp "${base}/${path}" "${overlay}/${path}"; fi
  done
  if ! patch --dry-run -f -s -R -p1 -d "${EXTERNALS}/dawn" < "${DAWN_PATCH}" >/dev/null; then
    patch -f -s -p1 -d "${EXTERNALS}/dawn" < "${DAWN_PATCH}"
  fi
); fi
if [[ ! -s "${icu_data}" ]]; then
  echo "incomplete skia externals, missing ${icu_data}: run git -C ${SKIA_BASE}/third_party/externals/icu checkout -- flutter" >&2
  exit 2
fi
touch "${ROOT}/source-ready"
