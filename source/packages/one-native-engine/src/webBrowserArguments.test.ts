import { expect, test } from 'bun:test'
import { webBrowserArguments } from './webBrowserArguments'

test('the test browser stays in the process that starts it when started elevated', () => {
  expect(webBrowserArguments('profile', [])).toContain('--do-not-de-elevate')
})

test('the browser opens a blank page last, after its profile and media switches', () => {
  const media = ['--use-fake-ui-for-media-stream']
  const args = webBrowserArguments('C:\\Temp\\one-web-browser-x', media)
  expect(args).toContain('--use-fake-ui-for-media-stream')
  expect(args).toContain('--user-data-dir=C:\\Temp\\one-web-browser-x')
  expect(args.at(-1)).toBe('about:blank')
})
