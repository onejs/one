import { expect, open, test } from 'one/test'

test('open a route and press a button', async () => {
  const app = await open('/counter')
  await app.getByRole('button', { name: 'Count 0' }).tap()
  await expect(app.getByRole('button', { name: 'Count 1' })).toExist()
})

test(
  'edit a native text box on Windows',
  async () => {
    const app = await open({ path: '/', appearance: 'light' })
    await app.getByRole('textbox', { name: 'Message' }).fill('café 日本語')
    await app.clock.settle()
    await expect(app.getByText('Entered café 日本語')).toExist()
    await app.screenshot('windows-message')
  },
  { targets: ['windows'] },
)
