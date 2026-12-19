import { expect, test } from 'bun:test'
import { javaArgumentFile } from './java'

test('an argument file holds one quoted argument a line', () => {
  expect(javaArgumentFile(['-cp', 'lib/d8.jar', 'com.android.tools.r8.D8'])).toBe(
    '"-cp"\n"lib/d8.jar"\n"com.android.tools.r8.D8"\n',
  )
})

test('a Windows path, a space and a last empty argument survive the file, a backslash and a quote escaped', () => {
  expect(
    javaArgumentFile(['C:\\Users\\dev\\My App\\build\\fonts.jar', 'say "hi"', '']),
  ).toBe('"C:\\\\Users\\\\dev\\\\My App\\\\build\\\\fonts.jar"\n"say \\"hi\\""\n""\n')
})
