#!/bin/sh
# take-release.sh [--push]: prepare Windows for the release on main.
# commits onto the `windows` branch with source, packages/one, release, examples and site
# exactly as main has them, and leaves everything else on the branch alone. --push starts the
# Windows workflow, whose passing run is what publishes Windows for that version
set -e
cd "$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
git fetch -q origin +refs/heads/main:refs/remotes/origin/main +refs/heads/windows:refs/remotes/origin/windows
GIT_INDEX_FILE=$(git rev-parse --absolute-git-dir)/take-release.index
export GIT_INDEX_FILE
parts='source packages/one release examples site'
git read-tree origin/windows
git rm -r -q --cached $parts
for part in $parts; do git read-tree --prefix="${part}/" "origin/main:${part}"; done
tree=$(git write-tree)
title=$(git log -1 --format='%s' origin/main -- release)
commit=$(git commit-tree "${tree}" -p origin/windows -m "ci: build Windows for ${title}")
echo "main: ${title}"
echo "commit: ${commit}"
if [ "$1" = "--push" ]; then git push -q origin "${commit}:refs/heads/windows"; echo pushed; fi
