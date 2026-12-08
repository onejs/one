---
title: watchFile
---

`watchFile(path)` marks a file a loader reads, so that `one dev` re-runs the loader when the file changes. Set up [Node declarations](environment.md#server-module-types) for the file-system import.

```tsx fileName=app/blog/[slug].tsx
import { watchFile } from 'one'
import { readFile } from 'node:fs/promises'

export async function loader({ params: { slug } }) {
  const filePath = `./content/${slug}.mdx`
  watchFile(filePath)
  const content = await readFile(filePath, 'utf-8')
  return { content }
}
```

- `path` is absolute or relative to the project root, the same path you pass to `readFile`. A directory path re-runs the loader when its entries change.
- A change under a page's loader refetches that page's data without a reload. A change under a layout's loader reloads the pages inside the layout.
- Does nothing in production builds, in the browser and on native.
- See [Loaders: file-watching HMR](routing-loader.md#file-watching-hmr).
