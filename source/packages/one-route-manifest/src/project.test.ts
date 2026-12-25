import { afterAll, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join } from '../../one-bundler/src/hostPaths'
import { discoverProjectRoutes } from './project'

const workspace = mkdtempSync(join(tmpdir(), 'one-route-project-'))
afterAll(() => rmSync(workspace, { recursive: true, force: true }))

function project(name: string, files: Record<string, string>) {
  const root = join(workspace, name)
  for (const [path, contents] of Object.entries(files)) {
    mkdirSync(dirname(join(root, path)), { recursive: true })
    writeFileSync(join(root, path), contents)
  }
  return root
}

const page = 'export default function Page() { return null }\n'

test('a routes folder below the root is named by its `/`-separated router root', async () => {
  const root = project('nested', { 'src/routes/index.tsx': page })
  expect((await discoverProjectRoutes(root)).routerRoot).toBe('src/routes')
})

test('a route config keys each route file by its `/`-separated path', async () => {
  const root = project('config', {
    'routes.ts':
      "import { index, route } from 'one/routes'\nexport default [index('./pages/home.tsx'), route('/blog/:slug', './pages/blog/post.tsx')]\n",
    'pages/home.tsx': page,
    'pages/blog/post.tsx': page,
  })
  const routes = await discoverProjectRoutes(root)
  expect(routes.routerRoot).toBe('.')
  expect(
    routes
      .scan()
      .manifest.pages.map(({ file }) => file)
      .sort(),
  ).toEqual(['./pages/blog/post.tsx', './pages/home.tsx'])
})

test('a route config refuses a route file outside the project', async () => {
  const root = project('escaping/app', {
    'routes.ts':
      "import { index } from 'one/routes'\nexport default [index('../shared/home.tsx')]\n",
  })
  project('escaping/shared', { 'home.tsx': page })
  const routes = await discoverProjectRoutes(root)
  expect(() => routes.scan()).toThrow('route source must be inside the project')
})

test('a flat project watches its own files, never those of its dependencies or output', async () => {
  const root = project('flat', { 'index.tsx': page })
  const routes = await discoverProjectRoutes(root)
  expect(routes.kind).toBe('flat')
  expect(routes.watches(join(root, 'index.tsx'))).toBe(true)
  expect(routes.watches(join(root, 'node_modules', 'kit', 'index.tsx'))).toBe(false)
  expect(routes.watches(join(root, 'dist', 'index.tsx'))).toBe(false)
})
