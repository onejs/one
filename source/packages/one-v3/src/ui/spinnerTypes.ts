// the two sizes UIKit's activity indicator has, 20 and 37 points
export type SpinnerSize = 'regular' | 'large'

export type SpinnerProps = {
  size?: SpinnerSize
  color?: string
  'aria-label'?: string
  'data-testid'?: string
}
