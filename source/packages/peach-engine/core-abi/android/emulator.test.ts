import { expect, test } from 'bun:test'
import { startEmulator } from './emulator'

test('the emulator starts with its window shown, which windowsHide would start hidden on Windows', () => {
  const starts: unknown[] = []
  startEmulator('emulator', 'Pixel_9', (command, options) => {
    starts.push({ command, options })
    return { exited: Promise.resolve(0), unref() {} }
  })
  expect(starts).toEqual([
    {
      command: ['emulator', '-avd', 'Pixel_9'],
      options: { stdio: ['ignore', 'ignore', 'ignore'], windowsHide: false },
    },
  ])
})
