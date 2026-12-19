import { expect, test } from 'bun:test'
import { readStaticTemplate } from '@one/runtime/core/web/static-template'
import { staticTemplateCompiler } from './staticTemplateCompiler'

const compile = (contents: string) =>
  staticTemplateCompiler().transform!.run(
    { contents, loader: 'tsx' } as never,
    '/app/page.tsx',
    { mode: 'production' } as never,
    'file',
  ) as { contents: string } | undefined

function templateTexts(contents: string) {
  const [, encoded, count] = /\("([^"]+)",(\d+),/.exec(contents)!
  const bytes = Uint8Array.from(atob(encoded!), (byte) => byte.charCodeAt(0))
  return readStaticTemplate(bytes, Number(count))
    .filter((node) => node.text)
    .map((node) => new TextDecoder().decode(node.text))
}

test('templates plain text', () => {
  const output = compile('export const A = () => <div><p title="Tom">Do not</p></div>')
  expect(templateTexts(output!.contents)).toEqual(['Do not'])
})

test('leaves text and attributes with an HTML entity to the JSX transform', () => {
  for (const source of [
    'export const A = () => <div><p>Don&apos;t &copy; 2026</p></div>',
    'export const A = () => <div><p title="Tom &amp; Jerry">Tom</p></div>',
  ])
    expect(compile(source)).toBeUndefined()
})

test('templates an ampersand that starts no entity', () => {
  const output = compile(
    'export const A = () => <div className="[&_svg]:size-4"><p title="R&D">Q&A, Tom & Jerry;</p></div>',
  )
  expect(templateTexts(output!.contents)).toEqual(['Q&A, Tom & Jerry;'])
})
