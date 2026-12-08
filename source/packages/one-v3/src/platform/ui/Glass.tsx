import { use } from 'react'
import { SkinContext } from '../../skin/context'
import { Skinned } from '../../skin/Skinned'
import type { CSSProperties } from '../../jsx'
import type { GlassProps } from './glassTypes'

// UI.Blur's default backdrop: a blur under a veil that follows the color scheme,
// fainter for clear glass
const BACKDROP: CSSProperties = {
  backdropFilter: 'blur(10px)',
  colorScheme: 'light dark',
  backgroundColor: 'light-dark(rgba(255,255,255,0.15),rgba(0,0,0,0.15))',
}
const CLEAR_BACKDROP: CSSProperties = {
  ...BACKDROP,
  backgroundColor: 'light-dark(rgba(255,255,255,0.05),rgba(0,0,0,0.05))',
}

export function Glass({
  style,
  variant = 'regular',
  interactive: _interactive,
  tint,
  skin,
  skinState,
  ...props
}: GlassProps) {
  const activeSkin = use(SkinContext)
  const skinRole = skin ?? (activeSkin?.roles.has('ios.glass') ? 'ios.glass' : undefined)
  if (skinRole && activeSkin?.roles.has(skinRole)) {
    return <Skinned skin={skinRole} state={skinState} style={style} {...props} />
  }
  return (
    <div
      {...props}
      style={{
        ...(variant === 'clear' ? CLEAR_BACKDROP : BACKDROP),
        ...(tint ? { backgroundColor: tint } : undefined),
        ...style,
      }}
    />
  )
}
