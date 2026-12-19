import { expect, test } from 'bun:test'
import { QueryFeature } from './css-query-encode'
import { MediaQueryList } from './dom-media'
import { parseMediaQueryWithCssTree } from './dom-media-parse'

// the core's mediaMatch for constant programs: run the encoded instructions on a stack
function mediaMatch(bytes: Uint8Array) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  const stack: boolean[] = []
  for (let i = 0; i < view.getUint32(16, true); i++) {
    const feature = view.getUint8(20 + i * 16)
    if (feature === QueryFeature.True) stack.push(true)
    else if (feature === QueryFeature.False) stack.push(false)
    else if (feature === QueryFeature.Not) stack.push(!stack.pop())
    else if (feature === QueryFeature.Or) {
      const right = stack.pop()!
      stack.push(stack.pop()! || right)
    }
    else throw new Error(`unexpected feature ${feature}`)
  }
  return stack[0]!
}
const matches = (query: string) => new MediaQueryList(query, { mediaMatch }).matches

test('an empty media query list matches', () => {
  expect(matches('')).toBe(true)
  expect(matches('  ')).toBe(true)
  expect(new MediaQueryList('', { mediaMatch }).media).toBe('')
  expect(parseMediaQueryWithCssTree('').code.map(({ feature }) => feature)).toEqual([
    QueryFeature.True,
  ])
})

test('other constant lists keep their result', () => {
  expect(matches('all')).toBe(true)
  expect(matches('print')).toBe(false)
  expect(matches('not all')).toBe(false)
  expect(matches('print, screen')).toBe(true)
  // a no-break space isn't CSS whitespace
  expect(matches('\u00a0')).toBe(false)
})

test('an empty media query list matches in a build without the runtime CSS compiler', () => {
  process.env.PEACH_RUNTIME_CSS_COMPILER = '0'
  try {
    expect(matches('')).toBe(true)
  } finally {
    delete process.env.PEACH_RUNTIME_CSS_COMPILER
  }
})
