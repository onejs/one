import { expect, test } from 'bun:test'
import { nativeClipboardData } from './native-paste'

test('getData matches the text format case-insensitively', () => {
  const data = nativeClipboardData([{ kind: 'text', text: 'hello' }])
  for (const format of ['text/plain', 'text', 'Text', 'TEXT', 'Text/Plain'])
    expect(data.getData(format)).toBe('hello')
  expect(data.getData('text/html')).toBe('')
})
