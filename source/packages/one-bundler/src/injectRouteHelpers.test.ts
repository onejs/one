import { afterEach, expect, test } from 'bun:test'
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { injectRouteHelpers } from './injectRouteHelpers'

const directories: string[] = []
afterEach(() => {
  for (const directory of directories.splice(0))
    rmSync(directory, { recursive: true, force: true })
})

function routeFile(content: string) {
  const directory = mkdtempSync(join(tmpdir(), 'one-route-helpers-'))
  directories.push(directory)
  const file = join(directory, 'index.tsx')
  writeFileSync(file, content)
  return file
}

// git checks a route file out with \r\n on Windows unless the repository says otherwise
test('a route file keeps its own line endings and one blank line after its imports', async () => {
  for (const lineBreak of ['\n', '\r\n']) {
    const lines = (...each: string[]) => each.join(lineBreak)
    const file = routeFile(
      lines(
        "import { Text } from 'react-native'",
        '',
        'export default function Page() {',
        '  return <Text />',
        '}',
        '',
      ),
    )
    expect(await injectRouteHelpers(file, '/', 'type')).toBe(true)
    expect(readFileSync(file, 'utf8')).toBe(
      lines(
        "import { Text } from 'react-native'",
        "import type { RouteType } from 'one'",
        '',
        "type Route = RouteType<'/'>",
        '',
        'export default function Page() {',
        '  return <Text />',
        '}',
        '',
      ),
    )
    expect(await injectRouteHelpers(file, '/', 'type')).toBe(false)
  }
})
