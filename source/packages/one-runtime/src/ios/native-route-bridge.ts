const listeners = new Set<(source: string) => void>()

declare global {
  var peachRouteRequestsChanged: (source: string) => void
}
globalThis.peachRouteRequestsChanged = (source) => {
  for (const changed of listeners) changed(source)
}

export function createNativeRouteBridge<Request>() {
  return {
    observe(callback: (requests: Request[]) => void) {
      const changed = (source: string) => callback(JSON.parse(source))
      listeners.add(changed)
      changed(__peachCall('routeRequests'))
      return () => {
        listeners.delete(changed)
      }
    },
    async navigate(operation: string, path: string) {
      __peachCall('routeNavigate', operation, path)
    },
  }
}
