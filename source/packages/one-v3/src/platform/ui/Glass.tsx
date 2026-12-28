import { use } from 'react'
import { SkinContext } from '../../skin/context'
import { Skinned } from '../../skin/Skinned'
import { GlassFallback } from './GlassFallback'
import type { GlassProps } from './glassTypes'

// for platforms with no glass of their own: clear, over whatever fallback is given
export function Glass({
  style,
  variant: _variant,
  interactive: _interactive,
  tint,
  fallback,
  skin,
  skinState,
  children,
  ...props
}: GlassProps) {
  const activeSkin = use(SkinContext)
  const skinRole = skin ?? (activeSkin?.roles.has('ios.glass') ? 'ios.glass' : undefined)
  if (skinRole && activeSkin?.roles.has(skinRole)) {
    return (
      <Skinned skin={skinRole} state={skinState} style={style} {...props}>
        {children}
      </Skinned>
    )
  }
  return (
    <div
      {...props}
      style={{ position: 'relative', zIndex: 0, backgroundColor: tint, ...style }}
    >
      <GlassFallback>{fallback}</GlassFallback>
      {children}
    </div>
  )
}
