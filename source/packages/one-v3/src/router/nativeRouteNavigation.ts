import { router, routerStore } from './routeContext'

export function navigateNativeRoute(operation: string, path: string) {
  if (!routerStore.navigationRef.isReady()) return
  switch (operation) {
    case 'push':
      void router.push(path)
      return
    case 'replace':
      void router.replace(path)
      return
    case 'back':
      router.back()
      return
    default:
      throw new Error(`unknown native route navigation operation: ${operation}`)
  }
}
