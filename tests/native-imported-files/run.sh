#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
bun test ./tests/native-imported-files/files.test.ts
