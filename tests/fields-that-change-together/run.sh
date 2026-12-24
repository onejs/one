#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
bun test ./tests/fields-that-change-together/states.test.ts
