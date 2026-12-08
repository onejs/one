import { useLayoutEffect } from 'react'
import { useAppRuntime } from './routeContext'
import type { ScrollPolicy } from './navigation'

export function ScrollBehavior({ disable = false }: { disable?: ScrollPolicy }) {
  const { navigation } = useAppRuntime()
  useLayoutEffect(() => navigation.registerScrollPolicy(disable), [disable, navigation])
  return null
}
