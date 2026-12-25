import { expect, test } from 'bun:test'
import { commandLineBatches, commandLineBudget } from './commandLine'

const windows = { platform: 'win32', environment: {} } as const
const linux = { platform: 'linux', environment: {} } as const

const sources = (count: number) =>
  Array.from(
    { length: count },
    (_, index) =>
      `C:\\Users\\dev\\app\\.one\\native\\android\\bundle-cache\\sources\\${String(index).padStart(64, '0')}.tsx`,
  )

test('a Windows build of hundreds of modules runs in batches that each fit 32,767 characters', () => {
  const command = ['C:\\bun\\bun.exe', 'build', '--target=browser', '--format=cjs']
  const items = sources(300)
  const batches = commandLineBatches(command, items, windows)
  expect(batches.length).toBeGreaterThan(1)
  expect(batches.flat()).toEqual(items)
  for (const batch of batches) {
    const line = [...command, ...batch].map((argument) => `"${argument}"`).join(' ')
    expect(line.length).toBeLessThanOrEqual(32_767)
  }
})

test('a macOS build of thousands of modules runs in batches that leave ARG_MAX its headroom', () => {
  const environment = { PATH: '/usr/bin:/bin' }
  const items = Array.from({ length: 7152 }, (_, index) =>
    String(index).padStart(206, '/'),
  )
  const batches = commandLineBatches(['bun', 'build'], items, {
    platform: 'darwin',
    environment,
  })
  expect(batches).toHaveLength(2)
  expect(batches.flat()).toEqual(items)
  const strings = Object.entries(environment).map((entry) => entry.join('='))
  for (const batch of batches) {
    const size = ['bun', 'build', ...batch, ...strings].reduce(
      (sum, text) => sum + Buffer.byteLength(text) + 1 + 8,
      0,
    )
    expect(size).toBeLessThanOrEqual(1024 * 1024 - 2048)
  }
})

test('a command that fits runs once, whatever the host', () => {
  const items = sources(3)
  expect(commandLineBatches(['bun', 'build'], items, windows)).toEqual([items])
  expect(commandLineBatches(['bun', 'build'], items, linux)).toEqual([items])
  expect(commandLineBatches(['bun', 'build'], [], linux)).toEqual([])
})

test('the environment shares the POSIX budget, and Windows keeps it apart', () => {
  const environment = { PATH: 'x'.repeat(100_000) }
  expect(commandLineBudget({ platform: 'darwin', environment })).toBeLessThan(
    commandLineBudget({ platform: 'darwin', environment: {} }),
  )
  expect(commandLineBudget({ platform: 'win32', environment })).toBe(32_767)
})

test('an argument longer than any command line is refused', () => {
  expect(() => commandLineBatches(['bun'], ['x'.repeat(40_000)], windows)).toThrow(
    'does not fit a win32 command line',
  )
})
