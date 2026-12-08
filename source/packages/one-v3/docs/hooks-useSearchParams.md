---
title: useSearchParams
---

Without a schema, `useSearchParams()` returns the screen's path and query parameters as a read-only `URLSearchParams`. With a [Standard Schema](#typed-search-params), it returns the validated query and a function to update it.

## Usage

```tsx
import { useSearchParams } from 'one'

// URL: /products?sort=price&category=electronics

export default function Products() {
  const searchParams = useSearchParams()

  const sort = searchParams.get('sort')           // 'price'
  const category = searchParams.get('category')   // 'electronics'
  const missing = searchParams.get('missing')     // null

  return <p>Sorted by {sort}</p>
}
```

## URLSearchParams methods

All the read methods of `URLSearchParams` work:

```tsx
const searchParams = useSearchParams()

searchParams.get('key')        // string | null
searchParams.has('key')        // boolean
searchParams.getAll('tag')     // string[], one entry per repeated key

for (const [key, value] of searchParams) {
  console.log(key, value)
}

searchParams.toString()        // 'key=value&other=123'
```

## Repeated parameters

Use `getAll()` when a key repeats:

```tsx
// URL: /filter?tag=react&tag=typescript&tag=native

const searchParams = useSearchParams()
const tags = searchParams.getAll('tag')
// tags = ['react', 'typescript', 'native']
```

## Typed search params

Pass a [Standard Schema](https://standardschema.dev) to read the query as typed values and get a function that updates it. Zod, Valibot, ArkType, [Effect's Standard Schema adapter](https://effect.website/docs/v4/schema/standard-schema), and other libraries that implement the standard work. The examples below use Zod (`bun add zod`).

```tsx
import { useSearchParams } from 'one'
import { z } from 'zod'

export const tableParams = z.object({
  page: z.coerce.number().default(1),
  tags: z.preprocess(
    (value) => (Array.isArray(value) ? value : value === undefined ? [] : [value]),
    z.array(z.string())
  ),
})

export function Table() {
  const [{ page, tags }, update] = useSearchParams(tableParams)

  // page is a number, tags is a string[]
  return (
    <>
      <button type="button" onClick={() => update({ page: page + 1 })}>Next</button>
      <button type="button" onClick={() => update({ tags: null }, { replace: true })}>Clear tags</button>
    </>
  )
}
```

The schema receives only the query: each key as a string, or as an array of strings when the key repeats, so a schema that wants an array should accept both forms. Path params (including a catch-all) and the hash are left out, in a page or a layout, even when a query key has the same name as a path param. The `{ global }` option works as [below](#global-option).

### Updating

`update(partial, { replace? })` merges into the screen's URL and navigates with `router.push`, or `router.replace` with `{ replace: true }`. Path params, other query keys and the hash are kept. `null` or `undefined` removes a key. A screen that is mounted but not focused, such as a hidden tab, writes to its own URL.

A schema cannot turn a value back into text, so values are written by one rule: a string, number or boolean is written as is, and an array of those becomes a repeated key. For a field whose output is not one of these (a `Date` for instance), `update` takes the schema's input type, the text the schema reads. Anything else throws a `TypeError`.

### Invalid URLs

If the schema rejects the URL, `useSearchParams` throws a `SearchValidationError` while rendering, so the nearest error boundary handles it and the rest of the page is unaffected. Schemas that use `.default` or `.catch` read a bad URL as a good one.

Validation is synchronous: a schema that returns a promise throws a `TypeError`.

### Typed links

While it generates `routes.d.ts`, One finds the schemas your components pass to `useSearchParams`. An href written as `{ pathname, params }`, in a `Link` or a `router` call, is then checked against the destination's schema:

```tsx
<Link href={{ pathname: '/products', params: { page: 2, tags: ['a', 'b'] } }}>Page 2</Link>
```

The type checker rejects a misspelled key such as `pge` and a string such as `'two'` for `page`. A string `href` and `Link`'s `searchParams` prop are not checked against the schema.

A route's keys come from the schemas used by its route file, its layouts, and everything they import through relative or tsconfig path imports. Two components on one route that use the same key get the intersection of their types.

Discovery reads source text and does not run your code, so a schema has to be an exported `const`, or imported from one, for One to see it. A call it cannot follow, such as an inline schema, is reported once in the terminal and leaves that route untyped. Discovery reads `paths` from your tsconfig and from a tsconfig it extends by relative path, not from one it extends from a package.

Keys are plain and flat (`?page=2`), and arrays are repeated keys (`?tags=a&tags=b`).

### Validated search params in loaders

The same schemas validate the query on the server before a loader runs. One finds them the way it does for typed links, in the route file, its layouts and what they import, and the loader receives their output as `searchParams`:

```tsx fileName=app/products.tsx
import { useLoader, useSearchParams, type RouteType } from 'one'
import { z } from 'zod'

export const tableParams = z.object({ page: z.coerce.number().default(1) })

// generated in routes.d.ts from the useSearchParams call below
declare module 'one' {
  namespace OneRouter {
    interface __routes {
      SearchParamOutputs: {
        '/products': OneRouter.SearchOutputOf<typeof tableParams>
      }
    }
  }
}

export async function loader({
  searchParams,
}: RouteType<'/products'>['LoaderProps']) {
  // searchParams.page is a number, as the schema produces it
  return getProducts(searchParams?.page)
}

export default function Products() {
  const [{ page }] = useSearchParams(tableParams)
  const products = useLoader(loader)
  return <ProductList page={page} products={products} />
}
```

You do not write the `declare module` block; it is spelled out so the example stands alone.

There is nothing to register. Each schema validates its own copy of the query and the outputs are merged into one object. If a schema rejects the query, the server answers `400` with the issue messages and the loader does not run. If two schemas produce different values for the same key, or a schema returns something other than an object, the server answers `500`.

Where it applies:

- `searchParams` is passed for document requests and client navigations of [`ssr` routes](render-modes.md#ssr), to the page loader and the layout loaders above it. Each loader gets the schemas found from its own file and the layouts above it. It is optional in the type because it is absent in the cases below.
- An `ssr` route's client navigation and `refetchLoader` send the page's query to the loader request under the reserved key `__one_search`, so the server validates it and the loader receives `searchParams` as on a document request. Loader data is stored per query, so push, replace, back and forward each load the data for their own query. Other routes request the loader by path only and keep one entry per path.
- A query the schema rejects answers `400` and the loader does not run. A client navigation to it loads the URL as a document, so the server's `400` shows. A `refetchLoader` for it rejects and the loader data stays as it was.
- In a loader requested by client navigation, `request` carries the loader request URL, not the page URL. Read the query from `searchParams`.
- `ssg` and `spa` routes have no query at build time and get no `searchParams`, on document requests or client navigation.
- The query is validated before a [`loaderCache`](routing-loader.md#loader-cache) coalesced result is reused. Include the query in your cache key when the data depends on it.
- The generated Vercel function validates and passes `searchParams` the same way, with the same code as the other servers. It also runs the page loader again while rendering.
- Discovery follows static imports, so a schema in a component imported conditionally or with `import()` is not found, and a schema used by a component that does not render for a given URL is still checked. Schemas should accept the URLs of every state of the page.
- Validation parses input. It is not authentication or authorization.

### Arrays in URLs

Everywhere the router writes a URL (`href` params, `Link`'s `searchParams`, `update`, `setParams`), an array becomes a repeated key: `{ tags: ['a', 'b'] }` writes `?tags=a&tags=b`, which `getAll('tags')` and an array schema read back as `['a', 'b']`.

## Global option

By default, `useSearchParams` reads the URL of the screen it is in, so a screen under a pushed one keeps its own params. Pass `{ global: true }` to read the active URL instead:

```tsx
// follows the active route, even when this screen is not focused
const searchParams = useSearchParams({ global: true })
```

With a schema, pass it second: `useSearchParams(schema, { global: true })`.

## Read-only

The returned `URLSearchParams` is read-only. `set()`, `append()` and `delete()` throw:

```tsx
const searchParams = useSearchParams()

// these throw
searchParams.set('key', 'value')
searchParams.append('key', 'value')
searchParams.delete('key')
```

To change the query, use a schema's `update`, `router.setParams`, or navigate:

```tsx
import { useRouter, useSearchParams } from 'one'

function Filters() {
  const router = useRouter()
  const searchParams = useSearchParams()

  const updateSort = (sort: string) => {
    const params = new URLSearchParams(searchParams)
    params.set('sort', sort)

    router.push(`/products?${params.toString()}`)
  }
}
```

## useSearchParams vs useParams

| Hook | Returns | Use for |
| --- | --- | --- |
| `useParams()` | Plain object | Params as an object |
| `useSearchParams()` without a schema | `URLSearchParams` | The web API, repeated keys |

Without a schema, both include path params and query params; only the shape differs:

```tsx
// Route: /users/[id], URL: /users/alice?tab=profile
const { id, tab } = useParams()
// id === 'alice', tab === 'profile'

const searchParams = useSearchParams()
searchParams.get('id')  // 'alice'
searchParams.get('tab') // 'profile'
```

When a query key has the same name as a path param, the path value wins: for `/users/alice?id=bob&tab=profile`, both return `id` as `'alice'`. `useSearchParams(schema)` reads only the query, so its `id` is `'bob'`.

## Aliases

`useGlobalSearchParams` is `useActiveParams()`, and `useLocalSearchParams` is `useParams()`. Prefer the main names in new code.

## Related

- [Link](components-Link.md)
- [useParams](hooks-useParams.md): params as a plain object
- [useActiveParams](hooks-useActiveParams.md): the active route's params
- [usePathname](hooks-usePathname.md): the path alone
