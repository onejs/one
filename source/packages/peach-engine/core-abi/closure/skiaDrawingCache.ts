import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  constants,
  copyFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  writeFileSync,
} from 'node:fs'
import { dirname, join, relative, resolve } from 'node:path'
import { z } from 'zod'
import { nativeSkiaLayoutKey } from './nativeSkia'

const objectReceipt = z.object({
  files: z.array(z.string().refine((path) => !path.startsWith('<out>/'))).min(1),
  sha256: z.string(),
})
const receiptSchema = z.object({
  recipe: z.string(),
  objects: z.record(z.string(), objectReceipt),
})
type ObjectReceipt = z.infer<typeof objectReceipt>
const receiptName = 'drawing-inputs.json'

export function skiaDrawingCache(
  directory: string,
  skia: string,
  objects: string[],
  compiler: string,
  sdkSettings: string,
  siblings: string[],
  env: NodeJS.ProcessEnv,
) {
  const source = dirname(skia)
  const ninja = (tool: 'commands' | 'deps', targets: string[]) =>
    execFileSync('ninja', ['-t', tool, ...targets], {
      cwd: directory,
      env,
      encoding: 'utf8',
      maxBuffer: 32 << 20,
      windowsHide: true,
    })
  const recipe = createHash('sha256')
    .update(
      JSON.stringify([compiler, sdkSettings, nativeSkiaLayoutKey({ source: skia })]),
    )
    .update(
      ninja('commands', objects)
        .replaceAll(relative(directory, source), '<skia>')
        .replaceAll(source, '<skia>')
        .replaceAll(directory, '<out>'),
    )
    .digest('hex')
  const receipts: Record<string, ObjectReceipt> = {}
  const fileHashes = new Map<string, string>()
  const normalize = (path: string) => {
    const absolute = resolve(directory, path)
    if (absolute.startsWith(source + '/')) return '<skia>' + absolute.slice(source.length)
    if (absolute.startsWith(directory + '/'))
      return '<out>' + absolute.slice(directory.length)
    return absolute
  }
  const digest = (files: string[]) => {
    const hash = createHash('sha256')
    for (const file of files) {
      const path = file.replace(/^<skia>\//, source + '/')
      let current = fileHashes.get(path)
      if (current === undefined) {
        if (!existsSync(path)) return ''
        current = createHash('sha256').update(readFileSync(path)).digest('hex')
        fileHashes.set(path, current)
      }
      hash.update(file).update('\0').update(current)
    }
    return hash.digest('hex')
  }
  const candidates = siblings.slice(0, 8).flatMap((root) => {
    const path = join(root, receiptName)
    if (!existsSync(path)) return []
    try {
      const parsed = receiptSchema.safeParse(JSON.parse(readFileSync(path, 'utf8')))
      return parsed.success && parsed.data.recipe === recipe
        ? [{ root, objects: parsed.data.objects }]
        : []
    } catch (error) {
      if (error instanceof SyntaxError) return []
      throw error
    }
  })
  const pending = objects.filter((object) => {
    for (const candidate of candidates) {
      const receipt = candidate.objects[object]
      const cached = join(candidate.root, object)
      if (!receipt || !existsSync(cached) || digest(receipt.files) !== receipt.sha256)
        continue
      const target = join(directory, object)
      mkdirSync(dirname(target), { recursive: true })
      copyFileSync(cached, target, constants.COPYFILE_FICLONE)
      receipts[object] = receipt
      return false
    }
    return true
  })
  return {
    pending,
    save() {
      if (pending.length) {
        const deps = new Map<string, string[]>()
        let files: string[] | undefined
        for (const line of ninja('deps', pending).split('\n')) {
          const match = /^(.*): #deps \d+, deps mtime \d+ \(VALID\)$/.exec(line)
          if (match) {
            files = []
            deps.set(match[1]!, files)
          } else if (files && line.startsWith('    ')) {
            files.push(normalize(line.trim()))
          } else files = undefined
        }
        for (const [object, files] of deps) {
          // ninja must regenerate any inputs owned by this output directory.
          const sha256 =
            files.length &&
            files.every((file) => !file.startsWith('<out>/')) &&
            digest(files)
          if (sha256) receipts[object] = { files, sha256 }
        }
      }
      writeFileSync(
        join(directory, receiptName),
        JSON.stringify({ recipe, objects: receipts }),
      )
    },
  }
}
