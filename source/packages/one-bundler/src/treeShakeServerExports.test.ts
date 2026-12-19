import { expect, test } from 'bun:test'
import { parseSync } from './oxc'
import { transformTreeShakeClient } from './treeShakeServerExports'

async function shake(code: string) {
  const result = await transformTreeShakeClient(code, '/app/route.tsx')
  const out = result?.code ?? code
  expect(parseSync('route.tsx', out).errors).toEqual([])
  return out.replace(/\s+/g, ' ').trim()
}

const server = "import { db } from './db.server'\n"
const page = 'export default function Page() { return title }\n'
const loader = 'export async function loader() { return query(cache) }\n'

test('removes leading server declarators of one statement', async () => {
  expect(
    await shake(
      `${server}const query = db.query, cache = new Map(), title = 'Home'\n${loader}${page}`,
    ),
  ).toBe(
    "const title = 'Home' export function loader(){} export default function Page() { return title }",
  )
  expect(
    await shake(
      `${server}const query = db.query,\n  cache = new Map(),\n  title = 'Home'\n${loader}${page}`,
    ),
  ).toBe(
    "const title = 'Home' export function loader(){} export default function Page() { return title }",
  )
})

test('removes server declarators around a kept one', async () => {
  expect(
    await shake(
      `${server}const query = db.query, title = 'Home', cache = new Map()\n${loader}${page}`,
    ),
  ).toBe(
    "const title = 'Home' export function loader(){} export default function Page() { return title }",
  )
  expect(
    await shake(
      `${server}const title = 'Home', query = db.query, cache = new Map()\n${loader}${page}`,
    ),
  ).toBe(
    "const title = 'Home' export function loader(){} export default function Page() { return title }",
  )
})

test('removes leading server exports of one statement', async () => {
  expect(
    await shake(
      'export const loader = async () => 1, generateStaticParams = async () => [], other = 3\nexport default function Page() { return other }\n',
    ),
  ).toBe(
    'export const other = 3; export function loader(){} export function generateStaticParams() {}; export default function Page() { return other }',
  )
})
