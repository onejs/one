import type { ReactNode } from 'react'
import { unwrapText } from './unwrapText'

export const Notice = ({
  children,
  theme = 'yellow',
  disableUnwrap,
}: {
  children?: ReactNode
  theme?: 'yellow' | 'green' | 'red' | 'blue'
  disableUnwrap?: boolean
}) => {
  return (
    <div className={`docs-notice theme-${theme} no-opacity-fade`}>
      <div className="docs-notice-text text-parent">
        {disableUnwrap ? children : unwrapText(children)}
      </div>
    </div>
  )
}
