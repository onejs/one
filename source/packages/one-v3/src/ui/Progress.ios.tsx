import { createContext, use, useMemo, type ReactElement, type ReactNode } from 'react'
import { ProgressView as IOSProgressView } from '../platform/generated/Controls.native'
import { SkinContext } from '../skin/context'
import { hasSkinRole, renderPart, type PartProps } from './parts'
import * as Parts from './Progress.tsx'
import {
  formatProgress,
  progressAttributes,
  progressShare,
  progressState,
  type ProgressRootProps,
  type ProgressState,
} from './progressTypes'

export type { ProgressRootProps, ProgressState, ProgressStatus } from './progressTypes'

type ProgressContextValue = {
  state: ProgressState
  formatted: string
  label: string | undefined
}

const ProgressContext = createContext<ProgressContextValue | null>(null)

const FILL = { width: '100%' }

export function Root(props: ProgressRootProps): ReactElement {
  const skin = use(SkinContext)
  if (hasSkinRole(props.children, skin, props.skin ?? 'progress'))
    return <Parts.Root {...props} />
  return <SystemRoot {...props} />
}

function SystemRoot({
  value,
  min = 0,
  max = 100,
  format,
  locale,
  children,
  'aria-label': label,
  ...props
}: ProgressRootProps): ReactElement {
  const formatted = formatProgress(value, { min, max, format, locale })
  const context = useMemo(
    () => ({ state: progressState(value, min, max), formatted, label }),
    [value, min, max, formatted, label],
  )
  const { state } = context
  return (
    <ProgressContext value={context}>
      {renderPart(
        'div',
        state,
        { ...progressAttributes(state), 'aria-label': label, children },
        props,
      )}
    </ProgressContext>
  )
}

export function Track(props: PartProps<ProgressState>): ReactElement {
  const progress = use(ProgressContext)
  if (!progress) return <Parts.Track {...props} />
  const { children: _children, ...partProps } = props
  const { state, label } = progress
  return renderPart(
    'div',
    state,
    {
      ...progressAttributes(state),
      // a regular indeterminate ProgressView is a 20pt UIActivityIndicatorView.
      style: state.value === null ? { minHeight: 20, minWidth: 20 } : undefined,
      children: (
        <IOSProgressView
          value={
            state.value === null
              ? undefined
              : progressShare(state.value, state.min, state.max)
          }
          total={1}
          label={label}
          style={FILL}
          swiftStyle={{ labelsHidden: true }}
        />
      ),
    },
    partProps,
  )
}

export function Indicator(props: PartProps<ProgressState>) {
  return use(ProgressContext) ? null : <Parts.Indicator {...props} />
}

export function Label(props: PartProps<ProgressState>): ReactElement {
  const progress = use(ProgressContext)
  if (!progress) return <Parts.Label {...props} />
  const { state } = progress
  return renderPart('span', state, progressAttributes(state), props)
}

export function Value(
  props: Omit<PartProps<ProgressState>, 'children'> & {
    children?: (formatted: string, value: number | null) => ReactNode
  },
): ReactElement {
  const progress = use(ProgressContext)
  if (!progress) return <Parts.Value {...props} />
  const { children, ...partProps } = props
  const { state, formatted } = progress
  return renderPart(
    'span',
    state,
    {
      ...progressAttributes(state),
      'aria-hidden': true,
      children: children ? children(formatted, state.value) : formatted,
    },
    partProps,
  )
}
