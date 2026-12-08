export function setServerData(): never {
  throw new Error('Cannot setServerData on the client')
}

export function watchFile() {}

export function setResponseHeaders(): never {
  throw new Error('Cannot setResponseHeaders on the client')
}

export function readServerData() {
  return undefined
}

export function trackLoaderDependencies<T>(
  _register: (path: string) => void,
  run: () => T,
) {
  return run()
}

export function runWithRequestContext(
  run: () => Promise<Response | null>,
): Promise<Response | null> {
  return run()
}
