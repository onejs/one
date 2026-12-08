import { platformValue, PlatformValue } from '@one/runtime/value/client'
import { CoreContext } from '@one/runtime/web/react-client'
import { useContext, useMemo } from 'react'
import type { Value } from './valueContract'

export function useKeyboardValues(): Readonly<{
  height: Value<number>
  progress: Value<number>
  visible: Value<number>
}> {
  const core = useContext(CoreContext)
  if (!core) throw new Error('useKeyboardValues requires a One root')

  return useMemo(
    () => ({
      height: platformValue(core, PlatformValue.keyboardHeight),
      progress: platformValue(core, PlatformValue.keyboardProgress),
      visible: platformValue(core, PlatformValue.keyboardVisible),
    }),
    [core],
  )
}
