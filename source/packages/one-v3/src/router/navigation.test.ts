import { beforeEach, expect, test } from 'bun:test'

process.env.ONE_PLATFORM = 'web'
const calls: string[] = []
let state: unknown
// the page reloaded at the third entry of the tab's history
const reloaded = { __one: { key: 7, index: 2, href: '/c', visibleHref: '/c' } }
Object.assign(globalThis, {
  window: {
    location: {
      pathname: '/c',
      search: '',
      hash: '',
      href: 'http://localhost/c',
      origin: 'http://localhost',
    },
    history: {
      scrollRestoration: 'auto',
      get state() {
        return state
      },
      pushState(next: unknown, _title: string, url: string) {
        calls.push(`pushState ${url}`)
        state = next
      },
      replaceState(next: unknown, _title: string, url: string) {
        calls.push(`replaceState ${url}`)
        state = next
      },
      go(delta: number) {
        calls.push(`go ${delta}`)
      },
    },
    addEventListener() {},
    removeEventListener() {},
    scrollX: 0,
    scrollY: 0,
    scrollTo() {},
  },
})

const { createRouteManifest } = await import('../../../one-route-manifest/src/manifest')
const { Navigation } = await import('./navigation')
const { sessionKey } = await import('./navigationSession')
const { connectBrowserHistory, currentHref, historyEntry } = await import(
  './browserHistory'
)

const manifest = createRouteManifest([
  './_layout.tsx',
  './index.tsx',
  './a.tsx',
  './b.tsx',
  './c.tsx',
  './d.tsx',
])

function reloadedNavigation() {
  state = reloaded
  const navigation = new Navigation(
    manifest,
    currentHref(),
    historyEntry(window.history.state),
  )
  connectBrowserHistory(navigation[sessionKey], (run) => run(navigation), {
    retain: () => () => {},
  } as never)
  calls.length = 0
  return navigation
}

beforeEach(() => {
  calls.length = 0
})

test('back after a reload goes back in the browser history', () => {
  const navigation = reloadedNavigation()
  expect(navigation.canGoBack()).toBe(true)
  navigation.back()
  expect(calls).toEqual(['go -1'])
})

test('dismissAll after a reload returns to the first browser entry', () => {
  const navigation = reloadedNavigation()
  navigation.dismissAll()
  expect(calls).toEqual(['go -2'])
})

test('dismiss past the reload entry goes back without rewriting the current one', async () => {
  const navigation = reloadedNavigation()
  await navigation.push('/d')
  calls.length = 0
  navigation.dismiss(2)
  expect(calls).toEqual(['go -2'])
})

test('back does not return to an entry clearHistory dropped', async () => {
  const navigation = reloadedNavigation()
  await navigation.push('/d')
  navigation.clearHistory()
  calls.length = 0
  navigation.back()
  expect(calls).toEqual([])
})
