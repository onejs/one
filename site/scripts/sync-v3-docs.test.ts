import { expect, test } from 'bun:test'
import { toMdx } from './sync-v3-docs'

test('a page checked out with `\\r\\n` line ends syncs as the same page with `\\n`', () => {
  const lines = ['---', 'title: Routing', '---', '', 'See [layouts](./layouts.md).', '']
  expect(toMdx('docs', 'routing', lines.join('\r\n'))).toBe(lines.join('\n').replace('./layouts.md', '/docs/layouts'))
})

test('a page titled by its heading takes the heading whole on any line end', () => {
  expect(toMdx('docs', 'routing', '# Routing\r\n\r\nPages live in routes.\r\n')).toBe(
    toMdx('docs', 'routing', '# Routing\n\nPages live in routes.\n'),
  )
  expect(toMdx('docs', 'routing', '# Routing\r\n\r\nPages live in routes.\r\n')).toStartWith(
    '---\ntitle: "Routing"\n',
  )
})
