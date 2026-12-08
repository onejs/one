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
import { iosFleetObjects } from './ios-fleet-objects'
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
  identity: string[]
  portablePrefixes?: readonly [string, string][]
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
    .filter((file) => /\.(h|hpp|cpp|c|inc|mm|m)$/.test(file) && !hosts.test(file))
    .sort()
  const place = (text: string, generated: string, root: string) => {
    let placed = replacePathPrefix(text, output, generated)
    if (realOutput !== output) placed = replacePathPrefix(placed, realOutput, generated)
    placed = replacePathPrefix(placed, repo, root)
    if (realRepo !== repo) placed = replacePathPrefix(placed, realRepo, root)
    return placed
  }
  const neutralize = (text: string) => {
    let value = place(text, '<out>', '<repo>')
    for (const [from, to] of input.portablePrefixes ?? []) {
      value = replacePathPrefix(value, from, to)
    }
    return value
  }
  const neutral = new Map(
    input.requests.map((request) => [
      request.label,
      JSON.stringify([request.source, ...request.args].map(neutralize)),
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
    async (directory, _previous, previousSiblings) => {
      const objects = input.requests.map(({ label }) => join(directory, label + '.o'))
      const fleet = input.target.startsWith('ios-')
        ? iosFleetObjects(directory, name, key)
        : undefined
      if (await fleet?.restore()) {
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
      const fileBytes = new Map<string, Buffer | null>()
      function readCached(file: string) {
        let bytes = fileBytes.get(file)
        if (bytes === undefined) {
          const full = join(directory, file)
          bytes = existsSync(full) ? readFileSync(full) : null
          fileBytes.set(file, bytes)
        }
        return bytes
      }
      // what an object in module `root` was compiled from, read against this module's sources
      function receipt(root: string, label: string) {
        const depFile = join(root, label + '.o.d')
        if (!existsSync(depFile)) return ''
        const hash = createHash('sha256').update(toolchain + neutral.get(label))
        for (const path of dependencyPaths(depFile)) {
          if (!path.startsWith(root + '/')) {
            hash.update(neutralize(path))
            continue
          }
          const file = path.slice(root.length + 1)
          const bytes = readCached(file)
          if (!bytes) return ''
          hash.update(file).update('\0').update(bytes)
        }
        return hash.digest('hex')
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
          const expected = receipt(sibling, label)
          if (!expected || readFileSync(last + '.inputs', 'utf8') !== expected) continue
          copyFileSync(last, object, constants.COPYFILE_FICLONE)
          writeFileSync(
            object + '.d',
            readFileSync(last + '.d', 'utf8').replaceAll(sibling + '/', directory + '/'),
          )
          writeFileSync(object + '.inputs', expected)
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
          writeFileSync(object + '.inputs', receipt(directory, label))
        }),
      )
      await fleet?.publish()
      return { objects }
    },
  )
}
