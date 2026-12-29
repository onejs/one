import { expect, open, test } from 'one/test'

for (const gesture of ['swipe', 'drag'] as const) {
  test(
    `${gesture} reaches the offscreen profile button`,
    async () => {
      const app = await open('/')
      await app.clock.settle()
      const profile = app.getByRole('button', { name: 'Open profile' })
      await expect(profile).toHaveCount(0)
      await app[gesture]({ x: 200, y: 690 }, { x: 200, y: 215 }, { durationMs: 450 })
      await app.clock.settle()
      await profile.tap()
      await app.clock.settle()
      expect((await app.getByText('Profile settings').count()) > 0).toBe(true)
    },
    { targets: ['android', 'ios'] },
  )
}

test(
  'a cancelled touch leaves the button ready for a double tap',
  async () => {
    const app = await open('/')
    await app.clock.settle()
    const point = { locator: app.getByRole('button', { name: 'Presses 0' }) }
    await app.touch([
      { point, phase: 'down', atMs: 0 },
      { point, phase: 'cancel', atMs: 50 },
    ])
    await app.clock.settle()
    await app.doubleTap(point)
    await app.clock.settle()
    await expect(app.getByRole('button', { name: 'Presses 2' })).toExist()
  },
  { targets: ['android', 'ios'] },
)

test(
  'longPress holds a visible button',
  async () => {
    const app = await open('/')
    await app.clock.settle()
    await app.longPress({ locator: app.getByRole('button', { name: 'Presses 0' }) })
    await app.clock.settle()
    await expect(app.getByRole('button', { name: 'Held' })).toExist()
  },
  { targets: ['android', 'ios'] },
)
