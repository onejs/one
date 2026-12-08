import { platformValue, PlatformValue } from '@one/runtime/value/client'
import { CoreContext } from '@one/runtime/web/react-client'
import { useContext, useMemo, type ContextType } from 'react'
import type { Value } from './valueContract'

export type WindowValues = Readonly<{
  width: Value<number>
  height: Value<number>
}>

type Core = NonNullable<ContextType<typeof CoreContext>>
const cachedByCore = new WeakMap<Core, WindowValues>()

function readWindowValues(core: Core): WindowValues {
  const existing = cachedByCore.get(core)
  if (existing) return existing
  const created: WindowValues = Object.freeze({
    width: platformValue(core, PlatformValue.width),
    height: platformValue(core, PlatformValue.height),
  })
  cachedByCore.set(core, created)
  return created
}

export function useWindowValues(): WindowValues {
  const core = useContext(CoreContext)
  if (!core) throw new Error('useWindowValues requires a One root')
  return useMemo(() => readWindowValues(core), [core])
}
