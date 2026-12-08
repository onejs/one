import { createHash } from 'node:crypto'
import { existsSync, realpathSync } from 'node:fs'
import { homedir } from 'node:os'
import { dirname, join, relative, resolve, sep } from 'node:path'
import { fileURLToPath } from 'node:url'
import { isCanvasKitBackend, skiaSourcesSha256 } from '../../scripts/canvaskit-manifest.ts'

const engine = resolve(dirname(fileURLToPath(import.meta.url)), '../..')
const canvaskitCache = join(homedir(), 'builders/canvaskit')

// closure links keep their own immutable Skia libraries.
export function wasmSkiaTree() {
  const key = createHash('sha256')
    .update(skiaSourcesSha256(engine))
    .digest('hex')
    .slice(0, 16)
  const root = join(canvaskitCache, 'closure', key)
  return { root, skia: join(root, 'skia'), libraries: join(root, 'out') }
}

export function assertStandaloneSkiaInputs(...paths: (string | undefined)[]) {
  const cache = existsSync(canvaskitCache) ? realpathSync(canvaskitCache) : canvaskitCache
  const isMutableSlot = (path: string) => {
    const [slot = ''] = path.split(sep, 1)
    const variant = slot.replace(/-[2-4]$/, '')
    return (
      isCanvasKitBackend(variant) || variant === 'profiling' || slot === 'measurement'
    )
  }
  for (const path of paths) {
    if (!path) continue
    if (
      isMutableSlot(relative(canvaskitCache, resolve(path))) ||
      isMutableSlot(relative(cache, realpathSync(path)))
    )
      throw new Error(
        `standalone core input is in a mutable CanvasKit build slot: ${path}. Use the closure cache or prepare private Graphite inputs with core-abi/gpu/web/build-skia.ts.`,
      )
  }
}
