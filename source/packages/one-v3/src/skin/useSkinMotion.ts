import { use, useLayoutEffect, type ReactElement } from 'react'
import { useReducedMotion } from '../platform/useReducedMotion'
import { useCurrent, useValue, Values } from '../platform/values'
import { SkinContext } from './context'

export function useSkinMotion(role: string, target: number): number {
  const profile = use(SkinContext)?.roles.get(role)?.motion
  const reduced = useReducedMotion()
  const spring = !reduced && profile?.kind === 'spring' ? profile : undefined
  const value = useValue(target)
  useLayoutEffect(() => () => value.stopAnimation(), [value])
  useLayoutEffect(() => {
    if (!spring) value.set(target)
    else if (value.get() !== target)
      void value.setSource(
        Values.spring(target, {
          ...spring,
          velocity: spring.velocity ?? value.velocity(),
        }),
      )
  }, [spring, target, value])
  const sampled = useCurrent(value)
  return spring ? sampled : target
}

// a skinned part drawn at its strip value, sprung by its role's motion
export function SkinMotion({
  role,
  target,
  children,
}: {
  role: string
  target: number
  children: (value: number) => ReactElement
}) {
  return children(useSkinMotion(role, target))
}
