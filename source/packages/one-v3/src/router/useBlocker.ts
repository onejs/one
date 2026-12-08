import { useEffect, useEffectEvent, useState } from 'react'
import { currentHref } from './browserHistory'
import { useAppRuntime, useRouteScope } from './routeContext'
import type {
  Blocker,
  BlockerFunction,
  NavigationTransition,
  TransitionBlocker,
} from './blockerTypes'

const unblocked: Blocker = { state: 'unblocked' }
const native = process.env.ONE_PLATFORM !== 'web'

export function useBlocker(shouldBlock: boolean | BlockerFunction): Blocker {
  const { navigation } = useAppRuntime()
  const scope = useRouteScope()
  const key = native ? (scope?.screenKey ?? scope?.entry.key) : undefined
  const [blocker, setBlocker] = useState<Blocker>(unblocked)
  const isBlocked = useEffectEvent((transition: NavigationTransition) =>
    typeof shouldBlock === 'function' ? shouldBlock(transition) : shouldBlock,
  )
  const enabled =
    native && typeof shouldBlock === 'function'
      ? shouldBlock({
          currentLocation: '',
          nextLocation: 'previous screen',
          historyAction: 'pop',
        })
      : Boolean(shouldBlock)

  useEffect(() => {
    if (!enabled) return
    const block: TransitionBlocker = (transition, proceed) => {
      if (!native && !isBlocked(transition)) return false
      const location =
        native && transition.historyAction === 'pop'
          ? 'previous screen'
          : transition.nextLocation
      let pending = true
      setBlocker({
        state: 'blocked',
        location,
        reset() {
          pending = false
          setBlocker(unblocked)
        },
        proceed() {
          if (!pending) return
          pending = false
          const proceeding: Blocker = { state: 'proceeding', location }
          setBlocker(proceeding)
          void proceed()
            .catch(console.error)
            .finally(() =>
              setBlocker((current) => (current === proceeding ? unblocked : current)),
            )
        },
      })
      return true
    }
    if (native)
      return navigation.subscribeNativeBlocker(key ?? navigation.entry().key, block)
    const detach = navigation.subscribeBlocker(block)
    function beforeUnload(event: BeforeUnloadEvent) {
      if (
        !isBlocked({
          currentLocation: currentHref(),
          nextLocation: '',
          historyAction: 'push',
        })
      )
        return
      event.preventDefault()
      event.returnValue = ''
    }
    window.addEventListener('beforeunload', beforeUnload)
    return () => {
      detach()
      window.removeEventListener('beforeunload', beforeUnload)
    }
  }, [enabled, key, navigation])

  return blocker
}
