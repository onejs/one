import { expect, test } from 'bun:test'
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { open, testSession } from '../../one-v3/src/testing/sdk'
import { androidTarget } from '../src/testNative/android'
import { nativeDriver } from '../src/testNative/transport'

test.skipIf(process.platform === 'win32')(
  'Android gestures use dp and leave locator taps in pixels',
  async () => {
    const dir = await mkdtemp(join(tmpdir(), 'one-adb-'))
    const adb = join(dir, 'adb')
    try {
      await writeFile(
        adb,
        `#!/bin/sh
echo "$@" >> "$0.log"
case "$*" in
  *resolve-activity*) echo dev.test/.Main ;;
  *start*) echo 'Status: ok' ;;
  *uiautomator*) echo '<hierarchy><node package="dev.test" text="Profile" bounds="[100,200][300,400]"/></hierarchy>' ;;
  *density*) printf 'Physical density: 420\\nOverride density: 320\\n' ;;
esac
`,
        { mode: 0o755 },
      )
      const launch = await androidTarget({ device: 'pixel', bundleId: 'dev.test' }, adb)
      const driver = nativeDriver(await launch({}))
      testSession({
        tests: [],
        target: 'android',
        open: async () => driver,
        capture: async () => '',
      })
      const app = await open()
      const locator = app.getByText('Profile')
      await app.swipe({ x: 200, y: 690 }, { x: 200, y: 215 }, { durationMs: 450 })
      await app.drag({ locator }, { locator, x: 5, y: 10 })
      await app.longPress({ locator })
      await locator.tap()
      await expect(app.native()).rejects.toThrow('iOS test interactions')
      await expect(app.events()).rejects.toThrow('iOS test interactions')
      await expect(app.swipe({ x: 0, y: 0 }, { x: 0, y: -1 })).rejects.toThrow(
        'coordinates',
      )
      await driver.close()
      const log = await readFile(adb + '.log', 'utf8')
      expect(log.match(/wm density/g)).toHaveLength(1)
      expect(log.split('\n').filter((line) => line.includes('input'))).toEqual([
        '-s pixel shell input swipe 400 1380 400 430 450',
        '-s pixel shell input swipe 200 300 110 220 300',
        '-s pixel shell input swipe 200 300 200 300 600',
        "-s pixel shell 'input' 'tap' '200' '300'",
      ])
    } finally {
      await rm(dir, { recursive: true, force: true })
    }
  },
)

test('iOS still receives timed samples and exposes state and events', async () => {
  const sequences: import('../../one-v3/src/testing/types').TouchSample[][] = []
  const driver = nativeDriver({
    snapshot: async () => [],
    tap: async () => {},
    fill: async () => {},
    screenshot: async () => {},
    settle: async () => {},
    close: async () => {},
    interactions: {
      async touch(samples) {
        sequences.push([...samples])
      },
      native: async () => ({
        route: '/',
        menu: null,
        element: null,
        keyboardFrame: null,
      }),
      events: async () => [],
    },
  })
  testSession({
    tests: [],
    target: 'ios',
    open: async () => driver,
    capture: async () => '',
  })
  const app = await open()
  const point = { x: 12, y: 40 }
  await app.swipe(point, { x: 12, y: 10 }, { durationMs: 30 })
  await app.longPress(point)
  await app.doubleTap(point, { intervalMs: 80 })
  await app.touch([
    { point, phase: 'down', atMs: 0 },
    { point, phase: 'cancel', atMs: 10 },
  ])
  expect(
    sequences.map((steps) => steps.map(({ phase, atMs }) => [phase, atMs])),
  ).toEqual([
    [
      ['down', 0],
      ['move', 15],
      ['move', 30],
      ['up', 30],
    ],
    [
      ['down', 0],
      ['up', 600],
    ],
    [
      ['down', 0],
      ['up', 32],
      ['down', 112],
      ['up', 144],
    ],
    [
      ['down', 0],
      ['cancel', 10],
    ],
  ])
  expect((await app.native()).route).toBe('/')
  expect(await app.events()).toEqual([])
})
