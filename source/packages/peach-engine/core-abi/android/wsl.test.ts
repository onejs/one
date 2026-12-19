import { expect, test } from 'bun:test'
import { wslPath } from './wsl'

test('a drive path lands under the drive folder WSL mounts', () => {
  expect(wslPath('C:\\Users\\dev\\.one\\native\\bun', '/mnt/')).toBe(
    '/mnt/c/Users/dev/.one/native/bun',
  )
  expect(wslPath('D:/build/app/.one/native/android', '/mnt/')).toBe(
    '/mnt/d/build/app/.one/native/android',
  )
  expect(wslPath('E:\\', '/')).toBe('/e')
  expect(wslPath('C:', '/mnt/')).toBe('/mnt/c')
})

test('repeated separators collapse and the path keeps its case', () => {
  expect(wslPath('C:\\Program Files\\\\Android\\Sdk', '/mnt/')).toBe(
    '/mnt/c/Program Files/Android/Sdk',
  )
})

test('a path WSL cannot reach by drive is refused', () => {
  expect(() => wslPath('\\\\server\\share\\app', '/mnt/')).toThrow('drive path')
  expect(() => wslPath('relative\\app', '/mnt/')).toThrow('drive path')
  expect(() => wslPath('/home/dev/app', '/mnt/')).toThrow('drive path')
})
