#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
bun test ./tests/control-styles/styles.test.ts
