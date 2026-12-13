// bun test --tsconfig-override ./tests/markdown/tsconfig.json tests/markdown
import { expect, mock, test } from 'bun:test'
import { renderToStaticMarkup } from 'react-dom/server'
import { Markdown } from '../../packages/one/dist-lib/packages/one/src/markdown/index.browser.js'
import { markdownSearch } from '../../source/packages/one-v3/src/platform/markdownSearch'
mock.module('@one/runtime/one/apple-app-services', () => ({ appleLinking: () => ({}) }))
mock.module('@one/runtime/ios/native-markdown', () => ({
  NativeMarkdown: () => <div>Native document</div>,
}))
mock.module('@one/route-manifest/loaders', () => ({ loaderJSXBrand: 'loader' }))
const { Markdown: MacMarkdown } =
  await import('../../source/packages/one-v3/src/platform/Markdown.macos')

const active = 'one-md-match one-md-active'
for (const Component of [Markdown, MacMarkdown]) {
  test(Component === Markdown ? 'published web entry' : 'macOS control', () => {
    const html = renderToStaticMarkup(
      <Component
        source={'😀**A**&amp;[B](https://example.com) 😀A&B'}
        search={{ query: '😀A&B', activeIndex: 0 }}
        userSelect="none"
      />,
    )
    expect(html.split(active)).toHaveLength(5)
    expect(html).toContain('<strong><span class="' + active + '">A</span></strong>')
    expect(html).toContain(
      '<a href="https://example.com"><span class="' + active + '">B</span></a>',
    )
    expect(html).toContain('<span class="one-md-match">😀A&amp;B</span>')
    expect(html).toContain('user-select:none')
  })

  test('skip component output and continue numbering after it', () => {
    const html = renderToStaticMarkup(
      <Component
        source={'hit\n\n<Card />\n\nhit'}
        renderBlock={() => <aside>hit</aside>}
        search={{ query: 'hit', activeIndex: 1 }}
      />,
    )
    expect(html).toContain('<aside>hit</aside>')
    expect(html.split(active)).toHaveLength(2)
    expect(html.indexOf(active)).toBeGreaterThan(html.indexOf('aside'))
  })
}

test('empty search keeps native renderer', () => {
  expect(
    renderToStaticMarkup(<MacMarkdown source="abc" search={{ query: '' }} />),
  ).toContain('Native document')
})

function render(source: string, query: string, streaming = false) {
  return renderToStaticMarkup(
    markdownSearch({ query, activeIndex: 99 })(source, streaming),
  )
}

test('literal, nonoverlapping, exact Unicode without normalization', () => {
  expect(render('aaaaa', 'aa').split('one-md-match')).toHaveLength(3)
  expect(render('é e\u0301 É', 'é').split('one-md-match')).toHaveLength(2)
  expect(render('😀', '\ud83d')).not.toContain('one-md-match')
  expect(render('abc.def', '.')).toContain('">.</span>')
  expect(render('aaa', 'aa')).not.toContain('one-md-active')
})

test('exclude syntax, destinations, image metadata and block boundaries', () => {
  expect(render('**a** [b](https://secret) ![secret](pic)', 'secret')).not.toContain(
    'one-md-match',
  )
  expect(render('**a**', '**')).not.toContain('one-md-match')
  expect(render('a\n\nb', 'ab')).not.toContain('one-md-match')
  expect(render('a![pic](url)b', 'ab')).not.toContain('one-md-match')
  expect(render('~~~\na*b\n~~~', 'a*b')).toContain('">a*b</span>')
})

test('streaming word spans share a match as the tail grows', () => {
  expect(render('one tw', 'one two', true)).not.toContain('one-md-match')
  expect(render('one two', 'one two', true).split('one-md-match')).toHaveLength(3)
})

test('native anchor cancels default navigation and calls handler once', () => {
  const open = mock(() => {})
  const event = { preventDefault: mock(() => {}) }
  const tree = markdownSearch({ query: 'hit' }, open)('[hit](https://example.com)', false)
  tree.props.children[0].props.children[0].props.onClick(event)
  expect(event.preventDefault).toHaveBeenCalledTimes(1)
  expect(open).toHaveBeenCalledTimes(1)
  expect(open).toHaveBeenCalledWith('https://example.com')
})
