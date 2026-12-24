#!/bin/sh
set -eu

cd "$(dirname -- "$0")/../.."
bun test ./tests/field-text/text.test.ts
