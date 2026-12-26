import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { copyFileSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { coreWasmSourceKey } from '../../../packages/peach-engine/core-abi/closure/ios-native-link-cache'
import { skiaSourcesSha256 } from '../../../packages/peach-engine/scripts/canvaskit-manifest'
import { executionOutputRoot } from '../../lib/execution-output-root.mjs'

// the Stage runtime `one test` and the stage template run on: the standalone Wasm
// core and the font its text measures with
const root = resolve(import.meta.dirname, '../../..')
export const stageFontPath =
  'packages/peach-conformance/src/assets/fonts/Figtree-Regular.ttf'
const font = join(root, stageFontPath)
export const stageRuntimeFiles = ['abi.wasm', 'font.ttf'] as const

export function stageRuntimeKey() {
  const sources = coreWasmSourceKey(root)
  if (!sources) throw new Error('Unable to fingerprint the standalone Wasm inputs')
  return createHash('sha256')
    .update(skiaSourcesSha256(join(root, 'packages/peach-engine')))
    .update(sources)
    .update(readFileSync(font))
    .digest('hex')
}

// `run` lets a caller admit the build in its own window
export function buildStageRuntime(
  work: string,
  run = (args: string[], env: NodeJS.ProcessEnv) => {
    execFileSync(args[0]!, args.slice(1), { cwd: root, env, stdio: [0, 2, 2] })
  },
) {
  run(
    [
      process.execPath,
      '--no-env-file',
      'packages/peach-engine/core-abi/closure/build.ts',
      'wasm',
      'abi',
    ],
    { ...process.env, PEACH_CLOSURE_OUT: work },
  )
  const runtime = join(work, 'wasm')
  copyFileSync(font, join(runtime, 'font.ttf'))
  return runtime
}

if (import.meta.main) {
  if (!process.argv.includes('--deliver')) {
    throw new Error('Use stage-runtime.ts --deliver')
  }
  const out = executionOutputRoot(root)
  mkdirSync(out, { recursive: true })
  const work = mkdtempSync(join(tmpdir(), 'one-stage-runtime-'))
  try {
    const runtime = buildStageRuntime(work)
    for (const file of stageRuntimeFiles) {
      copyFileSync(join(runtime, file), join(out, file))
    }
  } finally {
    rmSync(work, { recursive: true, force: true })
  }
}
