import { afterEach, expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { listDocs, summarizeDoc } from './mcpServer'

const directories: string[] = []
afterEach(() => {
  for (const directory of directories.splice(0))
    rmSync(directory, { recursive: true, force: true })
})

// git checks a doc out with \r\n on Windows unless the repository says otherwise
test('a doc keeps its front matter whatever its line endings', () => {
  for (const lineBreak of ['\n', '\r\n'])
    expect(
      summarizeDoc(
        [
          '---',
          'title: Routing',
          'description: "How files become routes"',
          '---',
          '# Routes',
          '',
          'Every file is a route.',
          '',
        ].join(lineBreak),
        'routing',
      ),
    ).toEqual({ title: 'Routing', summary: 'How files become routes' })
})

// the host names a nested doc's folder with `\` on Windows and `/` elsewhere
test('a nested doc takes the same slug on every host', async () => {
  const docs = mkdtempSync(join(tmpdir(), 'one-mcp-docs-'))
  directories.push(docs)
  mkdirSync(join(docs, 'guides'))
  writeFileSync(
    join(docs, 'guides', 'routing.md'),
    '# Routing\n\nEvery file is a route.\n',
  )
  expect((await listDocs(docs)).map(({ slug }) => slug)).toEqual(['guides/routing'])
})
