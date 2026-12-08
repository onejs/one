import { BarAppearanceContext } from '@one/runtime/ios/bar-appearance'
import { configureSwiftUIElement } from '@one/runtime/ios/native-swift-ui'
import { use, useLayoutEffect, useRef } from 'react'
import { useSkin } from '../../skin/context'
import { Skinned } from '../../skin/Skinned'
import { swiftStyleProps } from '../Containers.native'
import { swiftSystemVersion } from '../swiftUIRuntime.native'
import type { GlassProps } from './glassTypes'

export function Glass({
  style,
  variant = 'regular',
  interactive = false,
  tint,
  skin,
  skinState,
  children,
  ...props
}: GlassProps) {
  const activeSkin = useSkin()
  const skinRole = skin ?? (activeSkin?.roles.has('ios.glass') ? 'ios.glass' : undefined)
  const skinned = skinRole !== undefined && activeSkin?.roles.has(skinRole)
  const host = useRef<HTMLDivElement>(null)
  const { processColor } = use(BarAppearanceContext)
  const radius = typeof style?.borderRadius === 'number' ? style.borderRadius : 0
  const drawsGlass = swiftSystemVersion() >= 26
  const effect = drawsGlass ? variant : 'identity'
  useLayoutEffect(() => {
    const { swiftStyle } = swiftStyleProps({
      ...(!drawsGlass && { material: variant === 'clear' ? 'thin' : 'regular' }),
    })
    configureSwiftUIElement(host.current, 'OneNativeGlass', swiftStyle, {
      glassEffect: effect,
      interactive,
      tint: processColor(tint),
      shape: 'rect',
      cornerRadius: radius,
    })
  }, [drawsGlass, effect, interactive, processColor, radius, skinned, tint, variant])
  const hostStyle = {
    position: 'relative',
    zIndex: 0,
    ...style,
  } satisfies GlassProps['style']
  if (skinned) {
    return (
      <Skinned
        skin={skinRole}
        state={{ ...(interactive && { interactive }), effect, ...skinState }}
        style={hostStyle}
        render={({ children: content, ...element }) => (
          <div {...element} ref={host}>
            {content}
          </div>
        )}
        {...props}
      >
        {children}
      </Skinned>
    )
  }
  return (
    <div {...props} ref={host} style={hostStyle}>
      {children}
    </div>
  )
}
