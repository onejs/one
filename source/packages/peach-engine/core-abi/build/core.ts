import { createHash } from 'node:crypto'
import {
  constants,
  copyFileSync,
  existsSync,
  mkdirSync,
  readdirSync,
  readFileSync,
  realpathSync,
  writeFileSync,
} from 'node:fs'
import { dirname, join } from 'node:path'
import { usdHeaders } from '../../scripts/canvaskit-build-utils.ts'
import {
  nativeSkiaInputPrefixes,
  nativeSkiaLayoutKey,
  type NativeSkiaInputs,
} from '../closure/nativeSkia'
import { dependencyPaths, storedModule } from './store'

const trees = [
  'packages/peach-engine/native',
  'packages/peach-engine/core-abi',
  'packages/peach-engine/core-abi/build/emscripten-shim',
]
// each host's layer builds in the app's own output; a core source that reached into one would not compile here
const hosts =
  /^packages\/peach-engine\/(?:core-abi\/(?:ios|macos|android|linux|windows|react-native|web|gpu\/web|native|startup)|native\/canvaskit)\//

function replacePathPrefix(text: string, from: string, to: string) {
  if (!from || !text.includes(from)) return text
  let result = ''
  let index = 0
  while (index < text.length) {
    const match = text.indexOf(from, index)
    if (match === -1) return result + text.slice(index)
    const after = text[match + from.length]
    if (after === undefined || after === '/' || after === '=') {
      result += text.slice(index, match) + to
      index = match + from.length
    } else {
      result += text.slice(index, match + 1)
      index = match + 1
    }
  }
  return result
}

export async function coreModule(input: {
  repo: string
  output: string
  target: string
  generated: string[]
  compiler: string
  identity: [compilerVersion: string, skiaKey: string, sdkSettings: string]
  skia?: NativeSkiaInputs
  builderHome: string
  sdkPath: string
  requests: { source: string; label: string; args: string[] }[]
  run: (command: string, args: string[]) => Promise<void>
}) {
  const { repo, output } = input
  const realRepo = realpathSync(repo)
  const realOutput = realpathSync(output)
  const files = trees
    .flatMap((tree) =>
      readdirSync(join(repo, tree), { recursive: true, encoding: 'utf8' }).map((file) =>
        join(tree, file),
      ),
    )
    .filter((file) => /\.(h|hh|hpp|cpp|c|inc|mm|m)$/.test(file) && !hosts.test(file))
    .sort()
  const place = (text: string, generated: string, root: string) => {
    let placed = replacePathPrefix(text, output, generated)
    if (realOutput !== output) placed = replacePathPrefix(placed, realOutput, generated)
    placed = replacePathPrefix(placed, repo, root)
    if (realRepo !== repo) placed = replacePathPrefix(placed, realRepo, root)
    return placed
  }
  const normalizeSdk = (text: string) => replacePathPrefix(text, input.sdkPath, '<sdk>')
  const neutralize = (text: string) =>
    normalizeSdk(
      replacePathPrefix(place(text, '<out>', '<repo>'), input.builderHome, '<builders>'),
    )
  const headers = usdHeaders(join(repo, 'packages/peach-engine'))
  const neutral = new Map(
    input.requests.map((request) => [
      request.label,
      JSON.stringify([request.source, ...headers.inputs(request.args)].map(neutralize)),
    ]),
  )
  const toolchain = JSON.stringify([input.compiler, input.identity])
  const hash = createHash('sha256').update(toolchain + JSON.stringify([...neutral]))
  for (const name of input.generated)
    hash
      .update(name)
      .update('\0')
      .update(readFileSync(join(output, name)))
  for (const file of files)
    hash
      .update(file)
      .update('\0')
      .update(readFileSync(join(repo, file)))
  const name = 'core-' + input.target
  const key = hash.digest('hex').slice(0, 16)
  return storedModule(
    // a build carries objects over from recent modules for its own target and compile profile
    name,
    key,
    ['objects'],
    async (directory, _previous, previousSiblings, restored) => {
      const objects = input.requests.map(({ label }) => join(directory, label + '.o'))
      if (restored) {
        const missing = objects.find((object) => !existsSync(object))
        if (missing) throw new Error(`The iOS core archive is missing ${missing}`)
        return { objects }
      }
      const generated = join(directory, 'generated')
      mkdirSync(generated, { recursive: true })
      for (const name of input.generated)
        copyFileSync(
          join(output, name),
          join(generated, name),
          constants.COPYFILE_FICLONE,
        )
      for (const file of files) {
        mkdirSync(dirname(join(directory, file)), { recursive: true })
        copyFileSync(join(repo, file), join(directory, file), constants.COPYFILE_FICLONE)
      }
      const skia = input.skia
      const skiaPrefixes = skia ? nativeSkiaInputPrefixes(skia) : []
      const normalizeSkia = (text: string) => {
        for (const [path, token] of skiaPrefixes)
          text = replacePathPrefix(text, path, token)
        return text
      }
      const [compilerVersion, , sdkSettings] = input.identity
      const portableToolchain = JSON.stringify([
        input.compiler,
        compilerVersion,
        sdkSettings,
        skia ? nativeSkiaLayoutKey(skia) : '',
      ])
      const portable = new Map(
        input.requests.map(({ source, label, args }) => [
          label,
          JSON.stringify(
            [source, ...headers.inputs(args)].map((text) =>
              neutralize(normalizeSkia(text)),
            ),
          ),
        ]),
      )
      const fileBytes = new Map<string, Buffer | null>()
      function readCached(path: string) {
        let bytes = fileBytes.get(path)
        if (bytes === undefined) {
          bytes = existsSync(path) ? readFileSync(path) : null
          fileBytes.set(path, bytes)
        }
        return bytes
      }
      // what an object in module `root` was compiled from, read against this module's sources
      function receipt(root: string, label: string, portableSkia: boolean) {
        const depFile = join(root, label + '.o.d')
        if (!existsSync(depFile)) return ''
        const hash = createHash('sha256').update(
          portableSkia
            ? portableToolchain + portable.get(label)
            : toolchain + neutral.get(label),
        )
        for (const path of dependencyPaths(depFile)) {
          if (path.startsWith(root + '/')) {
            const file = path.slice(root.length + 1)
            const bytes = readCached(join(directory, file))
            if (!bytes) return ''
            hash.update(file).update('\0').update(bytes)
            continue
          }
          const key = portableSkia ? normalizeSkia(path) : path
          const prefix =
            portableSkia && skiaPrefixes.find(([, token]) => key.startsWith(token + '/'))
          if (prefix) {
            const bytes = readCached(prefix[0] + key.slice(prefix[1].length))
            if (!bytes) return ''
            hash.update(key).update('\0').update(bytes)
          } else {
            hash.update(neutralize(path))
          }
        }
        return (portableSkia ? '2:' : '') + hash.digest('hex')
      }
      function saveReceipt(label: string) {
        const object = join(directory, label + '.o')
        const stamp = receipt(directory, label, Boolean(skia))
        const depfile = object + '.d'
        writeFileSync(depfile, normalizeSdk(normalizeSkia(readFileSync(depfile, 'utf8'))))
        if (stamp) writeFileSync(object + '.inputs', stamp)
      }
      const candidates = previousSiblings.slice(0, 8)
      const pending: typeof input.requests = []
      for (const { source, label, args } of input.requests) {
        const object = join(directory, label + '.o')
        if (existsSync(object + '.inputs')) continue
        let reused = false
        // one edited source rebuilds one object: unchanged objects carry over across worktrees and recent builds
        for (const sibling of candidates) {
          const last = join(sibling, label + '.o')
          if (!existsSync(last) || !existsSync(last + '.inputs')) continue
          const previous = readFileSync(last + '.inputs', 'utf8')
          const expected = receipt(sibling, label, previous.startsWith('2:'))
          if (!expected || previous !== expected) continue
          copyFileSync(last, object, constants.COPYFILE_FICLONE)
          writeFileSync(
            object + '.d',
            readFileSync(last + '.d', 'utf8').replaceAll(sibling + '/', directory + '/'),
          )
          saveReceipt(label)
          reused = true
          break
        }
        if (reused) continue
        pending.push({ source, label, args })
      }
      console.log(
        `Building ${input.target} core. Compiling ${pending.length} of ${objects.length} objects`,
      )
      await Promise.all(
        pending.map(async ({ source, label, args }) => {
          const object = join(directory, label + '.o')
          await input.run(input.compiler, [
            ...args.map((text) => place(text, generated, directory)),
            '-MMD',
            '-MF',
            object + '.d',
            '-c',
            place(source, generated, directory),
            '-o',
            object,
          ])
          saveReceipt(label)
        }),
      )
      return { objects }
    },
  )
}
