import { expect, test } from 'bun:test'
import { parseUnifiedDiff } from './diff'

test('a blank line inside a hunk is an empty context line, as diff writes one without its space', () => {
  const [hunk] = parseUnifiedDiff(
    ['@@ -1,3 +1,3 @@', ' first', '', '-second', '+changed'].join('\n'),
    {
      intraline: false,
    },
  )
  expect(hunk?.lines).toEqual([
    { type: 'context', content: 'first', oldLine: 1, newLine: 1 },
    { type: 'context', content: '', oldLine: 2, newLine: 2 },
    { type: 'delete', content: 'second', oldLine: 3 },
    { type: 'add', content: 'changed', newLine: 3 },
  ])
})

test('a no-newline marker ends the line before it without a newline, after a hunk’s counted lines too', () => {
  const [hunk] = parseUnifiedDiff(
    [
      '@@ -1 +1 @@',
      '-old',
      '\\ No newline at end of file',
      '+new',
      '\\ No newline at end of file',
    ].join('\n'),
    { intraline: false },
  )
  expect(hunk?.lines).toEqual([
    { type: 'delete', content: 'old', oldLine: 1, noNewlineAtEnd: true },
    { type: 'add', content: 'new', newLine: 1, noNewlineAtEnd: true },
  ])
})

test('a blank line after a hunk’s counted lines is no part of it', () => {
  const [hunk] = parseUnifiedDiff(['@@ -1 +1 @@', '-old', '+new', ''].join('\n'), {
    intraline: false,
  })
  expect(hunk?.lines.map(({ type }) => type)).toEqual(['delete', 'add'])
})
