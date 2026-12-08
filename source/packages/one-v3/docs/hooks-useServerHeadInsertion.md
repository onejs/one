---
title: useServerHeadInsertion
---

`useServerHeadInsertion(callback)` adds markup to the document `<head>` during server rendering, from any component in the tree. It does nothing on the client and on native, so use it in web files.

## Usage

```tsx fileName=components/CustomHeadContent.web.tsx
import { useServerHeadInsertion } from 'one'

function CustomHeadContent() {
  useServerHeadInsertion(() => (
    <>
      <meta name="custom-tag" content="my-value" />
      <link rel="preload" href="/fonts/custom.woff2" as="font" type="font/woff2" />
    </>
  ))

  return <div>Page content</div>
}
```

## When it runs

One calls the callbacks after rendering the page and puts what they return in `<head>`. Because they run after render, a callback can return what the tree collected while rendering, such as CSS-in-JS styles. In a streamed response, "after rendering" means after the first shell: a component that renders later, inside a pending Suspense boundary, registers too late.

The callback takes no arguments and returns a React element, usually a fragment of head elements:

```tsx fileName=components/PageTitle.web.tsx
useServerHeadInsertion(() => (
  <>
    <title>Page Title</title>
    <meta name="description" content="Page description" />
    <meta property="og:title" content="My Page" />
  </>
))
```

For a page's title and meta tags, [`<Head>`](components-Head.md) is simpler and also updates on client navigation.

## Type

```ts
type ServerHeadInsertionCallback = () => React.ReactElement

function useServerHeadInsertion(callback: ServerHeadInsertionCallback): void
```

## Related

- [`<Head />`](components-Head.md)
- [Dynamic OpenGraph images](guides-open-graph.md)
