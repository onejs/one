import { execFileSync } from 'node:child_process'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'
import { buildNativeParity } from '../../../../scripts/conformance/native-parity'

const here = dirname(fileURLToPath(import.meta.url))
const repo = resolve(here, '../../../..')

// compiles parity.cpp with the core's input sources natively, then answers
// each command line with one line of numbers
export async function runParityBinary(lines: readonly string[]): Promise<string[]> {
  const binary = await buildNativeParity({
    sources: [
      join(here, 'parity.cpp'),
      join(here, '../../native/core/host_now.cpp'),
      join(here, '../../native/core/input/scroll_physics.cpp'),
      join(here, '../../native/core/input/scroll_drag.cpp'),
      join(repo, 'packages/peach-engine/core-abi/build/emscripten-shim/motion-math.cpp'),
      join(here, '../../native/core/input/scroll_gesture.cpp'),
    ],
  })
  return execFileSync(binary, { input: lines.join('\n') + '\n', maxBuffer: 1 << 30 })
    .toString()
    .split('\n')
}
