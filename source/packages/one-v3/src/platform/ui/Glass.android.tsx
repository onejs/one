import { use } from 'react'
import { SkinContext } from '../../skin/context'
import { Skinned } from '../../skin/Skinned'
import { MaterialColor } from '../color/materialColor.ui.android'
import { useSystemScheme } from '../color/scheme.ui.android'
import type { GlassProps } from './glassTypes'

export function Glass({
  style,
  variant: _variant,
  tint: _tint,
  interactive: _interactive,
  skin,
  skinState,
  ...props
}: GlassProps) {
  useSystemScheme()
  const activeSkin = use(SkinContext)
  const skinRole = skin ?? (activeSkin?.roles.has('ios.glass') ? 'ios.glass' : undefined)
  if (skinRole && activeSkin?.roles.has(skinRole)) {
    return <Skinned skin={skinRole} state={skinState} style={style} {...props} />
  }
  return (
    <div
      {...props}
      style={{
        ...style,
        backgroundColor: MaterialColor.material.surfaceContainer,
      }}
    />
  )
}
