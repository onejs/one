import { afterAll, expect, test } from 'bun:test'
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { injectRouteHelpers } from './injectRouteHelpers'
import { parseSync } from './oxc'

const directory = await mkdtemp(join(tmpdir(), 'one-route-helpers-'))
afterAll(() => rm(directory, { recursive: true, force: true }))

const page = '\nexport default function Page() {\n  return null\n}\n'

async function inject(source: string, mode: 'runtime' | 'type') {
  const file = join(directory, `${mode}-${Math.random().toString(36).slice(2)}.tsx`)
  await writeFile(file, source)
  expect(await injectRouteHelpers(file, '/posts/[id]', mode)).toBe(true)
  const output = await readFile(file, 'utf-8')
  expect(parseSync('page.tsx', output).errors).toEqual([])
  return output
}

test('adds the route helper after a multi-line import', async () => {
  const output = await inject(
    `import {\n  useState,\n  useEffect,\n} from 'react'\n${page}`,
    'runtime',
  )
  expect(output).toStartWith(
    `import {\n  useState,\n  useEffect,\n} from 'react'\nimport { createRoute } from 'one'\n\nconst route = createRoute<'/posts/[id]'>()\n`,
  )
})

test('joins a multi-line import from one that ends in a comma', async () => {
  const output = await inject(`import {\n  Link,\n  useParams,\n} from 'one'\n${page}`, 'runtime')
  expect(output).toContain('useParams, createRoute } from')
  expect(output).toContain(`\n\nconst route = createRoute<'/posts/[id]'>()\n`)
})

test('joins a one-line import that ends in a comma', async () => {
  expect(await inject(`import type { Href, } from 'one'\n${page}`, 'type')).toStartWith(
    `import type { Href, RouteType } from 'one'\n\ntype Route = RouteType<'/posts/[id]'>\n`,
  )
})

test('ignores braces in comments beside an import', async () => {
  const output = await inject(
    `import {\n  useState, // }\n  useEffect,\n} from 'react'\nimport './page.css' // {\n${page}`,
    'runtime',
  )
  expect(output).toStartWith(
    `import {\n  useState, // }\n  useEffect,\n} from 'react'\nimport './page.css' // {\nimport { createRoute } from 'one'\n\nconst route = createRoute<'/posts/[id]'>()\n`,
  )
})
