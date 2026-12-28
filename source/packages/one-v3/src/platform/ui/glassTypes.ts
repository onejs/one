import type { CSSProperties } from '../../jsx'
import type { SkinnedState } from '../../skin/Skinned'
import type { ComponentPropsWithoutRef, ReactNode } from 'react'

export type GlassProps = Omit<ComponentPropsWithoutRef<'div'>, 'style'> & {
  style?: CSSProperties
  // clear lets more of the content behind show through
  variant?: 'regular' | 'clear'
  // reacts to touch and pointer where the platform's glass does
  interactive?: boolean
  // a color the glass takes on; the style's colorScheme picks light or dark glass
  tint?: string
  // drawn behind the children where the platform has no glass of its own
  fallback?: ReactNode
  skin?: string
  skinState?: SkinnedState
}
