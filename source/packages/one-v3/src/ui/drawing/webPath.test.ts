import { expect, test } from 'bun:test'
import { pathFromSVG } from './webPath'

const svg = (data: string) => pathFromSVG(data)?.toSVGString()

test('reads arc flags packed without separators', () => {
  expect(svg('M0 0a10 10 0 1120 0')).toBe(svg('M0 0a10 10 0 1 1 20 0'))
  // Heroicons v1 "clock", as published and spaced out
  expect(svg('M12 8v4l3 3m6-3a9 9 0 11-18 0 9 9 0 0118 0z')).toBe(
    svg('M12 8v4l3 3m6-3a9 9 0 1 1-18 0 9 9 0 0 1 18 0z'),
  )
  expect(svg('M0 0a1 1 0 11.5.5')).toBe(svg('M0 0a1 1 0 1 1 .5 .5'))
})

test('rejects an arc flag that is not 0 or 1, and a short arc', () => {
  expect(pathFromSVG('M0 0a1 1 0 2 0 5 5')).toBeNull()
  expect(pathFromSVG('M0 0a1 1 0 1 0 5')).toBeNull()
  expect(pathFromSVG('M0 0a1 1 0 1')).toBeNull()
})
