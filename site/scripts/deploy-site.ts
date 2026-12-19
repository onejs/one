import { existsSync, mkdirSync, writeFileSync } from 'node:fs'
import { spawnSync } from 'node:child_process'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

// one deploy path for onestack.dev: preflight credentials, write dist/worker/wrangler.json
// if one build emitted dist/server/server.mjs + dist/assets, then deploy to onestack-dev.
// used by .github/workflows/deploy-site.yml and by hand.

const root = join(dirname(fileURLToPath(import.meta.url)), '..')
const configPath = join(root, 'dist', 'worker', 'wrangler.json')

const generated = join('dist', 'worker', 'wrangler.json')
if (!existsSync(configPath)) {
  const serverEntry = join(root, 'dist', 'server', 'server.mjs')
  const assetsDir = join(root, 'dist', 'assets')
  if (!existsSync(serverEntry) || !existsSync(assetsDir)) {
    console.error(`missing ${generated} (and dist/server/server.mjs): run one build first`)
    process.exit(1)
  }
  mkdirSync(dirname(configPath), { recursive: true })
  writeFileSync(
    configPath,
    JSON.stringify(
      {
        name: 'onestack-dev',
        main: '../server/server.mjs',
        compatibility_date: '2026-01-01',
        compatibility_flags: ['nodejs_compat'],
        assets: { directory: '../assets', binding: 'ASSETS', run_worker_first: true },
        routes: [{ pattern: 'onestack.dev/*', zone_name: 'onestack.dev' }],
      },
      null,
      2,
    ) + '\n',
  )
}

// never default or skip these: a deploy without credentials must fail loudly
const missing = ['CLOUDFLARE_API_TOKEN', 'CLOUDFLARE_ACCOUNT_ID'].filter(
  (key) => !process.env[key]
)
if (missing.length > 0) {
  console.error(`missing Cloudflare credentials: ${missing.join(', ')}`)
  console.error(
    'set them as GitHub Actions secrets (CLOUDFLARE_API_TOKEN, CLOUDFLARE_ACCOUNT_ID) or export them locally'
  )
  process.exit(1)
}

// run the workspace-pinned wrangler through bun: --no-install resolves the
// installed 4.95.0 from node_modules and fails instead of fetching.
const result = spawnSync(
  process.execPath,
  ['x', '--no-install', 'wrangler', 'deploy', '--config', configPath],
  {
    cwd: root,
    stdio: 'inherit',
    env: process.env,
    windowsHide: true,
  }
)

if (result.error) {
  console.error(`failed to run wrangler: ${result.error.message}`)
  process.exit(1)
}
process.exit(result.status ?? 1)
