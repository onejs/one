import { expect, test } from 'bun:test'
import { loaderRequestPath, parseLoaderRequest } from './loaders'

const paths = [
  // resolveHref encodes '=' in a param as %3D
  '/filter/year%3D2024',
  '/search/a%3Dcafe',
  '/x%3D2f',
  '/blog/a%20b',
  '/a_b/c=d',
  '/',
]

test('loader request paths round-trip', () => {
  for (const pathname of paths)
    for (const native of [false, true])
      for (const development of [false, true]) {
        const request = loaderRequestPath({ pathname, cacheKey: '123', native, development })
        expect(parseLoaderRequest(new URL(request, 'http://localhost'))?.pathname).toBe(
          pathname,
        )
      }
})

test('a proxy that percent-encodes "=" is tolerated', () => {
  for (const pathname of paths) {
    const request = loaderRequestPath({ pathname, cacheKey: '123' }).replaceAll('=', '%3D')
    expect(parseLoaderRequest(new URL(request, 'http://localhost'))?.pathname).toBe(pathname)
  }
})

test('a non-ASCII path keeps its length', () => {
  const pathname = `/blog/${encodeURIComponent('テスト記事の書き方について詳しく説明しま')}`
  const name = loaderRequestPath({ pathname, cacheKey: '1766200000000' }).split('/').at(-1)!
  // file systems cap a name at 255 bytes
  expect(name.length).toBeLessThanOrEqual(255)
  expect(name).toContain(pathname.slice('/blog/'.length))
})
