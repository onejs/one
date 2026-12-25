import { expect, test } from 'bun:test'
import { hostPath, resolve } from '@one/host-paths/path'
import { userBunPlugins, type BunPlugin } from './userBunPlugins'

const root = resolve('app')
const page = resolve(root, 'src/page.kit')
const environment = {
  name: 'client',
  consumer: 'client',
  mode: 'production',
  platform: 'web',
} as const

test('a user’s plugin meets a file by the host’s name for it and One reads its module path', async () => {
  const met: unknown[] = []
  const plugin: BunPlugin = {
    name: 'kit',
    setup(builder) {
      met.push(builder.config.root)
      builder.onResolve({ filter: /\.kit$/ }, ({ importer, resolveDir }) => {
        met.push(importer, resolveDir)
        return { path: hostPath(page) }
      })
      builder.onLoad({ filter: /\/src\/.*\.kit$/ }, ({ path }) => {
        met.push(path)
        const loaded = {
          contents: '',
          loader: 'js',
          watchFiles: [hostPath(page)],
        } as const
        return loaded
      })
    },
  }
  const [resolver, loader] = await userBunPlugins([plugin], root, 'browser')
  expect(
    resolver?.resolve?.(
      './page.kit',
      resolve(root, 'src/index.ts'),
      environment,
      'import',
    ),
  ).toMatchObject({ kind: 'file', path: page })
  expect(loader?.load?.filter.test(page)).toBe(true)
  expect(await loader?.load?.run(page, environment, 'file')).toMatchObject({
    watchFiles: [page],
  })
  expect(met).toEqual([
    hostPath(root),
    hostPath(resolve(root, 'src/index.ts')),
    hostPath(resolve(root, 'src')),
    hostPath(page),
  ])
})
