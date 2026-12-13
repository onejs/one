type Loader = <T>(namespace: string, version: string, name: string) => T

function load<T>(namespace: string, version: string, name: string): T {
  const loader: Loader | undefined = Reflect.get(globalThis, '__oneGI')
  if (!loader) throw new Error('one/linux-runtime runs only in a Linux app')
  return loader<T>(namespace, version, name)
}

// a function from an installed typelib, looked up on its first call
export function giFunction(namespace: string, version: string, name: string) {
  let fn: ((...args: unknown[]) => unknown) | undefined
  return (...args: unknown[]) => {
    fn ??= load<(...args: unknown[]) => unknown>(namespace, version, name)
    return fn(...args)
  }
}

// a class, interface or record; it resolves on first use, after the app has
// initialized its library (GStreamer types need Gst.init first)
export function giType<T extends object>(
  namespace: string,
  version: string,
  name: string,
): T {
  let type: T | undefined
  const resolve = () => (type ??= load<T>(namespace, version, name))
  const handler: ProxyHandler<T> = {
    get: (_, key) => Reflect.get(resolve(), key),
    set: (_, key, value) => Reflect.set(resolve(), key, value),
    has: (_, key) => Reflect.has(resolve(), key),
    getPrototypeOf: () => Reflect.getPrototypeOf(resolve()),
  }
  // a function target keeps instanceof working through the proxy
  return Reflect.construct(Proxy, [() => {}, handler])
}
