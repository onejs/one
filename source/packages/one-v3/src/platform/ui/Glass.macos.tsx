import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainerHost } from '@one/runtime/ios/native-container'
import { use, useLayoutEffect, useRef } from 'react'
import { SkinContext } from '../../skin/context'
import { Skinned } from '../../skin/Skinned'
import type { GlassProps } from './glassTypes'

// an NSGlassEffectView whose cornerRadius is the style's borderRadius; its
// children lay out in the glass's content view
export function Glass({
  style,
  variant: _variant,
  tint: _tint,
  fallback: _fallback,
  interactive = false,
  skin,
  skinState,
  children,
  ...props
}: GlassProps) {
  const activeSkin = use(SkinContext)
  const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
  // the glass draws its own corners; a host radius would clip them a second time
  const { borderRadius, ...hostStyle } = style ?? {}
  const radius = typeof borderRadius === 'number' ? borderRadius : 0
  useLayoutEffect(() => {
    controller.current?.send(
      new ContainerRecord(ContainerKind.macGlass).number(radius).flag(interactive),
    )
  }, [radius, interactive])
  const skinRole = skin ?? (activeSkin?.roles.has('ios.glass') ? 'ios.glass' : undefined)
  if (skinRole && activeSkin?.roles.has(skinRole)) {
    return (
      <Skinned skin={skinRole} state={skinState} style={style} {...props}>
        {children}
      </Skinned>
    )
  }
  return (
    // @ts-expect-error appkit clicks reach a div's handlers, which take mouse events
    <NativeContainerHost
      {...props}
      kind="macGlass"
      controller={controller}
      onEvent={ignoreEvent}
      style={hostStyle}
    >
      {children}
    </NativeContainerHost>
  )
}

function ignoreEvent() {}
