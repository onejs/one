import { existsSync } from 'node:fs'
import { appendFile, cp, mkdir, readdir, rm, writeFile } from 'node:fs/promises'
import { homedir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const script = fileURLToPath(import.meta.url)
const site = resolve(dirname(script), '..')
const worker = 'one-docs-preview-9d2a'
const url = 'https://' + worker + '.natewienert.workers.dev'
const config = join(site, 'dist/worker/wrangler.json')

// each deploy replaces the whole asset set, so a page loaded before it (or a cached
// HTML response) would request entry scripts, stylesheets, or chunks that no longer
// exist. every deploy lists the hashed root bundles and chunks of its recent builds,
// and the next one carries them forward from the live site (through a disk cache,
// since content-hashed files never change). static loaders under assets/ are not
// retained because the worker resolves any cache key to the current build.
const RETAINED_BUILDS = 12
const RETAINED_FOLDERS = ['c']
const RETAINED_ROOT_FILE = /^(?:client|one-style|one-server-style)-[a-z0-9]+\.(?:js|css)$/
const RETAINED_MANIFEST = 'retained-builds.json'

async function retainRecentBuilds(live: string) {
  const assets = join(site, 'dist/assets')
  const current: string[] = []
  for (const entry of await readdir(assets, { withFileTypes: true })) {
    if (entry.isFile() && RETAINED_ROOT_FILE.test(entry.name)) current.push(entry.name)
  }
  for (const folder of RETAINED_FOLDERS) {
    const dir = join(assets, folder)
    if (!existsSync(dir)) continue
    for (const file of await readdir(dir)) current.push(folder + '/' + file)
  }
  const response = await fetch(live + '/' + RETAINED_MANIFEST, { signal: AbortSignal.timeout(10_000) })
  if (!response.ok && response.status !== 404) {
    throw new Error('Retained build manifest returned HTTP ' + response.status)
  }
  const saved: unknown = response.ok ? await response.json() : []
  if (
    !Array.isArray(saved) ||
    !saved.every((build) => Array.isArray(build) && build.every((file) => typeof file === 'string'))
  ) {
    throw new Error('Unreadable retained build manifest at ' + live)
  }
  const builds: string[][] = [...saved, current].slice(-RETAINED_BUILDS)
  const inBuild = new Set(current)
  const carried = [...new Set(builds.flat())].filter((file) => !inBuild.has(file))
  const cache = join(homedir(), '.cache/one-docs-preview')
  await mkdir(cache, { recursive: true })
  let next = 0
  await Promise.all(
    Array.from({ length: 32 }, async () => {
      while (next < carried.length) {
        const file = carried[next++]
        const cached = join(cache, file)
        if (!(await Bun.file(cached).exists())) {
          const asset = await fetch(live + '/' + file, { signal: AbortSignal.timeout(20_000) })
          if (!asset.ok) throw new Error(live + '/' + file + ' returned HTTP ' + asset.status)
          await Bun.write(cached, asset)
        }
        const target = join(assets, file)
        await mkdir(dirname(target), { recursive: true })
        await cp(cached, target)
      }
    })
  )
  const keep = new Set(builds.flat())
  for (const entry of await readdir(cache, { withFileTypes: true })) {
    if (entry.isFile() && !keep.has(entry.name)) await rm(join(cache, entry.name))
  }
  for (const folder of RETAINED_FOLDERS) {
    const dir = join(cache, folder)
    await mkdir(dir, { recursive: true })
    for (const file of await readdir(dir)) {
      if (!keep.has(folder + '/' + file)) await rm(join(dir, file))
    }
  }
  await writeFile(join(assets, RETAINED_MANIFEST), JSON.stringify(builds))
  console.log('carried ' + carried.length + ' files from ' + (builds.length - 1) + ' earlier builds')
}

async function build(contrast: string) {
  const { $ } = await import('bun')
  const sha = (await $`git -C ${contrast} rev-parse HEAD`.text()).trim()
  await rm(join(site, 'dist'), { recursive: true, force: true })
  await $`bun scripts/sync-v3-docs.ts ${join(contrast, 'packages/one-v3/docs')}`.cwd(site)
  await $`bun scripts/generate-og-images.tsx`.cwd(site)
  await $`ONE_DEPLOY=cloudflare bun ${join(contrast, 'packages/one-v3/bin/one.js')} build`.cwd(site)

  await writeFile(join(site, 'dist/assets/version'), sha + '\n')
  await writeFile(join(site, 'dist/assets/robots.txt'), 'User-agent: *\nDisallow: /\n')
  await mkdir(dirname(config), { recursive: true })
  await cp(join(site, 'scripts/preview-release-worker.mjs'), join(dirname(config), 'preview.mjs'))
  await writeFile(
    config,
    JSON.stringify({
      name: worker,
      main: './preview.mjs',
      compatibility_date: '2026-01-01',
      compatibility_flags: ['nodejs_compat'],
      assets: { directory: '../assets', binding: 'ASSETS', run_worker_first: true },
      r2_buckets: [{ binding: 'RELEASES', bucket_name: 'soot-cf-demo-files' }],
      // rewrites made in the preview's edit mode (features/copyEdit); wrangler provisions it
      kv_namespaces: [{ binding: 'COPY_EDITS' }],
      workers_dev: true,
      preview_urls: false,
    }),
  )
}

async function checkPages(base: string, sha: string) {
  const pages = [
    // command names, not copy: the pages are rewritten often
    { path: '/docs/cli', matches: (html: string) => html.includes('one build') && html.includes('one upgrade') },
    { path: '/docs/quick-start', matches: (html: string) => html.includes('one create') },
    { path: '/version', matches: (body: string) => body.trim() === sha },
  ]
  await Promise.all(pages.map(async ({ path, matches }) => {
    const page = await fetch(base + path + '?sha=' + sha + '&t=' + Date.now(), {
      redirect: 'manual',
      signal: AbortSignal.timeout(10_000),
    })
    if (page.status !== 200 || !matches(await page.text())) {
      throw new Error(base + path + ' returned HTTP ' + page.status + ' or unexpected content')
    }
    console.log(base + path + ' returned 200 with expected content')
  }))
}

async function checkBuild(sha: string) {
  const { unstable_startWorker } = await import('wrangler')
  const local = await unstable_startWorker({
    config,
    envFiles: [],
    dev: {
      remote: false,
      watch: false,
      persist: false,
      inspector: false,
      logLevel: 'error',
      server: { hostname: '127.0.0.1', port: 0 },
    },
  })
  try {
    await checkPages((await local.url).origin, sha)
  } finally {
    await local.dispose()
  }
}

async function publish(sha: string) {
  const { $ } = await import('bun')
  const { CLOUDFLARE_ACCOUNT_ID, CLOUDFLARE_API_TOKEN, GITHUB_STEP_SUMMARY } = process.env
  if (!CLOUDFLARE_ACCOUNT_ID || !CLOUDFLARE_API_TOKEN) {
    throw new Error('Cloudflare account ID and API token are required')
  }

  const account = 'https://api.cloudflare.com/client/v4/accounts/' + CLOUDFLARE_ACCOUNT_ID
  const response = await fetch(account + '/workers/subdomain', {
    headers: { Authorization: 'Bearer ' + CLOUDFLARE_API_TOKEN },
    signal: AbortSignal.timeout(10_000),
  })
  if (!response.ok) throw new Error('Cloudflare subdomain lookup failed with HTTP ' + response.status)
  const { result } = await response.json()
  if (result?.subdomain !== 'natewienert') throw new Error('Unexpected Cloudflare account')
  const stamp = (await Bun.file(join(site, 'dist/assets/version')).text()).trim()
  if (sha !== stamp) throw new Error('Preview build source is ' + stamp + ', expected ' + sha)

  await retainRecentBuilds(url)
  await $`node ${script} check ${sha}`.cwd(site)
  await $`bun x --no-install wrangler deploy --config ${config} --name ${worker}`.cwd(site)
  for (const delay of [0, 1000, 2000, 4000, 8000, 10000, 10000]) {
    await Bun.sleep(delay)
    const live = await fetch(url + '/version?sha=' + sha + '&t=' + Date.now(), {
      signal: AbortSignal.timeout(5000),
    }).catch(() => null)
    if (live?.ok && (await live.text()).trim() === sha) {
      await checkPages(url, sha)
      if (GITHUB_STEP_SUMMARY) {
        await appendFile(GITHUB_STEP_SUMMARY, 'One docs preview for ' + sha + '\n\n' + url + '\n')
      }
      console.log(url)
      return
    }
  }
  throw new Error(url + '/version did not serve ' + sha)
}

const [command, input] = process.argv.slice(2)
if (command === 'build' && input) {
  await build(resolve(input))
} else if (command === 'check' && input && /^[a-f0-9]{40}$/.test(input)) {
  await checkBuild(input)
} else if (command === 'publish' && input && /^[a-f0-9]{40}$/.test(input)) {
  await publish(input)
} else {
  throw new Error('Usage: bun scripts/docs-preview.ts build <contrast-checkout> | publish <sha>; node scripts/docs-preview.ts check <sha>')
}
