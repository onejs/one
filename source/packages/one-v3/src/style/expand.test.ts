import { expect, test } from 'bun:test'
import { expandProperty } from './expand'

const font = (value: string) => {
  const { fontStyle, fontWeight, fontSize, lineHeight, fontFamily } =
    expandProperty('font', value) ?? {}
  return [fontStyle, fontWeight, fontSize, lineHeight, fontFamily]
}

test('the font shorthand takes any weight from 1 to 1000', () => {
  expect(font('450 16px Inter')).toEqual(['normal', '450', '16px', 'normal', 'Inter'])
  expect(font('italic 510 14px/20px "Inter Tight", sans-serif')).toEqual([
    'italic',
    '510',
    '14px',
    '20px',
    '"Inter Tight", sans-serif',
  ])
  expect(font('1 1rem Inter')[1]).toBe('1')
  expect(font('350.5 1rem Inter')[1]).toBe('350.5')
  expect(font('1000 1rem Inter')[1]).toBe('1000')
})

test('the other font values keep their parts', () => {
  expect(font('600 16px/1.4 Inter')).toEqual(['normal', '600', '16px', '1.4', 'Inter'])
  expect(font('bold 450px Inter')).toEqual(['normal', 'bold', '450px', 'normal', 'Inter'])
  expect(font('0/0 a')).toEqual(['normal', 'normal', '0', '0', 'a'])
  // no size follows the number
  expect(font('16 Inter')).toEqual(['normal', 'normal', '16', 'normal', 'Inter'])
  expect(expandProperty('font', '450')).toBeUndefined()
})
