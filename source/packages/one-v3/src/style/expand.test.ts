import { expect, test } from 'bun:test'
import { expandProperty } from './expand'

const sizeLineFamily = (font: string) => {
  const parts = expandProperty('font', font)
  return parts && [parts.fontSize, parts.lineHeight, parts.fontFamily]
}

test('font keeps a function with spaces whole as the size or the line height', () => {
  expect(sizeLineFamily('clamp(1rem, 2vw, 3rem) Inter')).toEqual([
    'clamp(1rem, 2vw, 3rem)',
    'normal',
    'Inter',
  ])
  expect(sizeLineFamily('700 calc(1rem + 2px)/1.5 "Open Sans", serif')).toEqual([
    'calc(1rem + 2px)',
    '1.5',
    '"Open Sans", serif',
  ])
  expect(sizeLineFamily('16px / calc(1em + (2px * 2)) Inter')).toEqual([
    '16px',
    'calc(1em + (2px * 2))',
    'Inter',
  ])
})

test('font splits a size and family without functions as before', () => {
  expect(sizeLineFamily('16px Inter')).toEqual(['16px', 'normal', 'Inter'])
  expect(sizeLineFamily("16px/1.5 'A  B'")).toEqual(['16px', '1.5', "'A  B'"])
  expect(sizeLineFamily('16px')).toBeUndefined()
})
