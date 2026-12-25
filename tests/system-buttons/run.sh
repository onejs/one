#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
bun test ./tests/system-buttons/buttons.test.ts
