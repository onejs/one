import type { IconProps } from './iconTypes'
import type { ReactElement } from 'react'

export function Icon({ icons }: IconProps): ReactElement | null {
  return icons.web ?? null
}

export type { IconColorRole, IconElements, IconProps } from './iconTypes'
