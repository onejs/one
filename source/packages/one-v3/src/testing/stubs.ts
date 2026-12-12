import type { OpenOptions } from './types'

export function installGlobals() {
  const originals = Object.getOwnPropertyDescriptors(globalThis)
  return {
    set(values: Record<string, unknown>) {
      for (const [key, value] of Object.entries(values))
        Object.defineProperty(globalThis, key, {
          value,
          writable: true,
          configurable: true,
        })
    },
    restore() {
      for (const key of Object.getOwnPropertyNames(globalThis)) {
        if (!Object.hasOwn(originals, key)) Reflect.deleteProperty(globalThis, key)
      }
      Object.defineProperties(globalThis, originals)
    },
  }
}

export function headlessStubs(options: OpenOptions, kernels: ReadonlyMap<string, Blob>) {
  const data = new Map(Object.entries(options.storage ?? {}))
  let clipboard = options.clipboard ?? ''
  const origin = 'http://one.test'
  const readData = globalThis.fetch
  const url = new URL(options.path ?? '/', origin)
  const mocks = new Map(
    Object.entries(options.fetch ?? {}).map(([path, response]) => [
      new URL(path, origin).href,
      response,
    ]),
  )
  return {
    storage: {
      length: () => data.size,
      key: (index: number) => [...data.keys()][index] ?? null,
      get: (name: string) => data.get(name) ?? null,
      set: (name: string, value: string) => void data.set(name, value),
      remove: (name: string) => void data.delete(name),
      clear: () => data.clear(),
    },
    globals: {
      window: globalThis,
      location: url,
      navigator: {
        userAgent: 'One test',
        clipboard: {
          readText: async () => clipboard,
          writeText: async (text: string) => {
            clipboard = text
          },
        },
      },
      alert() {},
      confirm: () => options.confirm ?? false,
      prompt: () => options.prompt ?? null,
      async fetch(input: string | URL | Request, init?: RequestInit) {
        const asset = new URL(input instanceof Request ? input.url : input, url)
        const target = asset.href
        const signal =
          init?.signal ?? (input instanceof Request ? input.signal : undefined)
        signal?.throwIfAborted()
        if (target.startsWith('data:')) return readData(target, init)
        const kernel = asset.origin === origin && kernels.get(asset.pathname)
        if (kernel)
          return new Response(kernel, { headers: { 'Content-Type': 'application/wasm' } })
        const response = mocks.get(target)
        if (!response) throw new TypeError(`No one/test fetch stub for ${target}`)
        return new Response(response.body, response)
      },
    },
  }
}
