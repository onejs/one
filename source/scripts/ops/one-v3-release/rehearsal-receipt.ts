import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { constants } from 'node:fs'
import { copyFile, mkdir, realpath, rm } from 'node:fs/promises'
import { basename, dirname, join, relative, resolve, sep } from 'node:path'
import { leavesFolder } from '@one/bundler/host-paths'
import { z } from 'zod'

export const releaseRepo = resolve(import.meta.dir, '../../..')
const digest = z.string().regex(/^[a-f0-9]{64}$/)
export const releaseReceiptSchema = z.object({
  format: z.literal(1),
  sourceCommit: z.string().regex(/^[0-9a-f]{40}$/),
  artifacts: z.array(
    z.object({
      path: z.string(),
      size: z.number().int().positive(),
      sha256: digest,
      contents: z.array(z.string()),
    }),
  ),
  runtimes: z.array(
    z.object({
      sdk: z.string(),
      fingerprint: digest,
      archive: digest,
      path: z.string(),
    }),
  ),
  steps: z.array(z.object({ number: z.number().int(), result: z.string() })),
})
type ReleaseReceipt = z.infer<typeof releaseReceiptSchema>

function sourceCommit() {
  if (
    execFileSync('git', ['status', '--porcelain'], {
      cwd: releaseRepo,
      encoding: 'utf8',
      windowsHide: true,
    }).trim()
  )
    throw new Error('Commit tracked release inputs before running the rehearsal')
  return execFileSync('git', ['rev-parse', 'HEAD'], {
    cwd: releaseRepo,
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
}

export async function fileSHA256(path: string) {
  const hash = createHash('sha256')
  for await (const chunk of Bun.file(path).stream()) hash.update(chunk)
  return hash.digest('hex')
}

// after a release publishes, npm and R2 hold its bytes, so the archives publishing
// verified and the steps' working directories go; the receipt, logs and anything
// else stay. a path that leaves the root or passes through a link stays too.
// returns what stayed, which leaves the release itself standing
export async function retireRehearsal(root: string, receipt: ReleaseReceipt) {
  const real = await realpath(root).catch((error: Error) => error)
  if (real instanceof Error) return [`${root}: ${real.message}`]
  const kept: string[] = []
  const retire = async (path: string, recursive: boolean) => {
    const target = join(real, path)
    const parent = dirname(target)
    const inside = relative(real, target)
    try {
      if (!inside || leavesFolder(inside) || (await realpath(parent)) !== parent)
        throw new Error('it is outside the rehearsal')
      await rm(target, { recursive, force: true })
    } catch (error) {
      kept.push(`${path}: ${error instanceof Error ? error.message : error}`)
    }
  }
  for (const { path } of receipt.artifacts) await retire(path, false)
  for (const path of [
    'one-home',
    'home',
    'native-release',
    'my-app',
    'starter',
    'compiled',
    'android-slice',
    'linux-slice',
    'linux-build',
  ])
    await retire(path, true)
  return kept
}

export async function beginRehearsal(output: string, producedCommit?: string) {
  const requested = resolve(output)
  const root = join(await realpath(dirname(requested)), basename(requested))
  const fromRepo = relative(await realpath(releaseRepo), root)
  if (!leavesFolder(fromRepo))
    throw new Error('Use a new rehearsal directory outside Contrast')
  const checkout = sourceCommit()
  const revision = producedCommit ?? checkout
  if (revision !== checkout)
    execFileSync('git', ['merge-base', '--is-ancestor', revision, checkout], {
      cwd: releaseRepo,
      windowsHide: true,
    })
  await mkdir(root)
  const receipt: ReleaseReceipt = {
    format: 1,
    sourceCommit: revision,
    artifacts: [],
    runtimes: [],
    steps: [],
  }
  const { artifacts, runtimes, steps } = receipt
  const save = () =>
    Bun.write(join(root, 'release-receipt.json'), JSON.stringify(receipt, null, 2) + '\n')
  await save()
  console.log('Source ' + revision)
  return {
    root,
    revision,
    artifacts,
    runtimes,
    async setRuntimes(list: typeof runtimes) {
      runtimes.push(
        ...list.map((runtime) => ({ ...runtime, path: relative(root, runtime.path) })),
      )
      await save()
    },
    async addArchives(archives: readonly string[]) {
      for (const archive of archives) {
        const contents = execFileSync('tar', ['-tzf', archive], {
          encoding: 'utf8',
          maxBuffer: 16 * 1024 * 1024,
          windowsHide: true,
        })
          .trim()
          .split('\n')
          .sort()
        artifacts.push({
          path: relative(root, archive),
          size: Bun.file(archive).size,
          sha256: await fileSHA256(archive),
          contents,
        })
      }
      await save()
    },
    async pass(number: number, result: string) {
      steps.push({ number, result })
      await save()
      console.log(`PASS ${number} ${result}`)
    },
    verifySource() {
      if (sourceCommit() !== checkout)
        throw new Error('The release source changed during rehearsal')
    },
  }
}

async function readProducedRelease(from: string) {
  const source = await realpath(from)
  const receipt = releaseReceiptSchema.parse(
    await Bun.file(join(source, 'release-receipt.json')).json(),
  )
  return { source, receipt }
}

export async function rehearseProducedRelease(
  output: string,
  from: string,
  portableReleases: readonly string[] = [],
) {
  const { source, receipt } = await readProducedRelease(from)
  const steps = [1, 2].map((number) => {
    const step = receipt.steps.find((entry) => entry.number === number)
    if (!step) throw new Error(`The produced release has no step ${number}`)
    return step
  })
  const inputs = receipt.artifacts.map((artifact) => ({
    source,
    artifact,
    path: artifact.path,
  }))
  const names = new Set(inputs.map(({ path }) => basename(path)))
  for (const from of portableReleases) {
    const portable = await readProducedRelease(from)
    if (portable.receipt.sourceCommit !== receipt.sourceCommit)
      throw new Error(`Portable release ${from} uses a different source commit`)
    if (!portable.receipt.steps.some(({ number }) => number === 2))
      throw new Error(`Portable release ${from} has no packed runtime receipt`)
    const runtimes = portable.receipt.artifacts.filter(
      ({ path, contents }) =>
        /^one-runtime-(?:android|linux|windows)-.+\.tgz$/.test(basename(path)) &&
        contents.includes('package/runtime.json'),
    )
    if (!runtimes.length)
      throw new Error(`Portable release ${from} has no runtime archive`)
    for (const artifact of runtimes) {
      const name = basename(artifact.path)
      if (names.has(name)) throw new Error(`Duplicate release archive ${name}`)
      names.add(name)
      inputs.push({ source: portable.source, artifact, path: join('runtimes', name) })
    }
  }
  const rehearsal = await beginRehearsal(output, receipt.sourceCommit)
  const archives = await Promise.all(
    inputs.map(async ({ source, artifact, path }) => {
      const archive = await realpath(resolve(source, artifact.path))
      const target = resolve(rehearsal.root, path)
      if (!archive.startsWith(source + sep) || !target.startsWith(rehearsal.root + sep))
        throw new Error(`${artifact.path} is outside the release directory`)
      await mkdir(dirname(target), { recursive: true })
      await copyFile(
        archive,
        target,
        constants.COPYFILE_EXCL | constants.COPYFILE_FICLONE,
      )
      return target
    }),
  )
  await rehearsal.addArchives(archives)
  for (const [index, artifact] of rehearsal.artifacts.entries()) {
    const expected = inputs[index]!.artifact
    if (
      artifact.size !== expected.size ||
      artifact.sha256 !== expected.sha256 ||
      JSON.stringify(artifact.contents) !== JSON.stringify(expected.contents)
    )
      throw new Error(`${artifact.path} does not match its production receipt`)
  }
  await rehearsal.setRuntimes(
    receipt.runtimes.map((runtime) => {
      if (
        !rehearsal.artifacts.some(
          ({ path, sha256 }) => path === runtime.path && sha256 === runtime.archive,
        )
      )
        throw new Error(`${runtime.sdk} does not name a packed runtime`)
      return { ...runtime, path: join(rehearsal.root, runtime.path) }
    }),
  )
  for (const { number, result } of steps) await rehearsal.pass(number, result)
  return rehearsal
}
