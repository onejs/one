import { expect, test } from 'bun:test'
import { nativeClipboardData } from './native-paste'

test('a pasted file is named from its path on a Windows host as on a POSIX one', () => {
  const data = nativeClipboardData([
    { kind: 'file', path: 'C:\\Users\\me\\shot.png', type: 'image/png' },
    { kind: 'file', path: '/Users/me/shot.png', type: 'image/png' },
  ])
  expect(data.files.map((file) => file.name)).toEqual(['shot.png', 'shot.png'])
})
