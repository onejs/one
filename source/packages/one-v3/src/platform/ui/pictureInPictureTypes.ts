import type { WebViewProps } from '../viewAttributes'
import type { ReactNode } from 'react'

export type PictureInPictureProps = WebViewProps & {
  children?: ReactNode
  /** asks for the pip window; acted on when it changes */
  active?: boolean
  /** enters pip when the app goes to the background */
  autoEnter?: boolean
  /** every real transition, including ones the system makes on its own */
  onActiveChange?: (active: boolean) => void
}
