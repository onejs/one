import type { SpinnerProps } from './spinnerTypes'
import type { ReactElement } from 'react'

// web: a ring the control draws itself, since there is no system spinner to
// host. it turns by SMIL so it needs no stylesheet, and takes the text color
// unless `color` is set.

export type { SpinnerProps, SpinnerSize } from './spinnerTypes'

const diameter = { regular: 20, large: 37 }

export function Spinner({
  size = 'regular',
  color,
  'aria-label': label = 'Loading',
  'data-testid': testId,
}: SpinnerProps): ReactElement {
  return (
    <svg
      role="progressbar"
      aria-label={label}
      data-testid={testId}
      width={diameter[size]}
      height={diameter[size]}
      viewBox="0 0 20 20"
      fill="none"
      style={{ color, flexShrink: 0 }}
    >
      <circle
        cx="10"
        cy="10"
        r="8"
        stroke="currentColor"
        strokeOpacity="0.2"
        strokeWidth="2"
      />
      <path
        d="M18 10a8 8 0 0 0-8-8"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
      >
        <animateTransform
          attributeName="transform"
          type="rotate"
          from="0 10 10"
          to="360 10 10"
          dur="0.8s"
          repeatCount="indefinite"
        />
      </path>
    </svg>
  )
}
