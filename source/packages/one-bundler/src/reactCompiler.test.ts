import { expect, test } from 'bun:test'
import { reactCompiler } from './reactCompiler'

test('a compiler filter reads a module id with `/` between its folders on every host', async () => {
  const seen: string[] = []
  const plugin = reactCompiler(
    'C:\\app',
    {
      react: {
        compiler: (id) => {
          seen.push(id)
          return false
        },
      },
    },
    'web',
  )
  await plugin.transform?.run(
    { contents: 'export default function Page() { return null }', loader: 'tsx' },
    'C:\\app\\src\\features\\Page.tsx',
    { name: 'client', consumer: 'client', mode: 'development', platform: 'web' },
    'file',
  )
  expect(seen).toEqual(['C:/app/src/features/Page.tsx'])
})
