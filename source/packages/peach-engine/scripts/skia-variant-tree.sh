# sourced by a builder under its tree lock. reads SKIA, SKIA_SOURCE and SKIA_BASE.
#
# SKIA is a build copy of SKIA_SOURCE (packages/peach-engine/skia), synced by
# content: a file whose bytes changed gets a fresh mtime and one whose bytes did
# not keeps its old one, so ninja rebuilds only what changed. every copy links
# the third-party dependencies of SKIA_BASE, the upstream checkout.

# a copy that was a git worktree of the retired fork checkout keeps its files, so
# its first sync stays incremental
if [[ -f "${SKIA}/.git" ]]; then
  rm "${SKIA}/.git"
  git -C "${SKIA_BASE}" worktree prune
  if [[ -e "${SKIA}" || -L "${SKIA}" ]]; then
    mv "${SKIA}" "${SKIA}.unregistered-$(date +%s)-$$"
  fi
fi
mkdir -p "${SKIA}"
# excluded paths are what the build fetches or links into the copy, so the sync keeps them
rsync -r --executability --checksum --delete \
  --exclude=/third_party/externals --exclude=/third_party/gn/ --exclude=/third_party/ninja/ \
  --exclude=/bin/gn --exclude='/bin/ninja*' --exclude=/modules/canvaskit/peach \
  "${SKIA_SOURCE}/" "${SKIA}/"
# a device tree replaces the link with a directory that overlays patched dawn files; a link
# left dangling when SKIA_BASE moved is relinked
if [[ ! -e "${SKIA}/third_party/externals" ]]; then
  # relative, so the copy still resolves after builders/ moves to another home or host
  ln -sfn "$(perl -MCwd=realpath -MFile::Spec -e 'print File::Spec->abs2rel(realpath($ARGV[0]), realpath($ARGV[1]))' \
    "${SKIA_BASE}/third_party/externals" "${SKIA}/third_party")" "${SKIA}/third_party/externals"
fi
"${SKIA}/bin/fetch-ninja"
