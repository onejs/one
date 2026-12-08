import {
  createContext,
  use,
  useId,
  useLayoutEffect,
  useMemo,
  useState,
  type ReactElement,
  type ReactNode,
} from 'react'
import { SkinContext } from '../skin/context'
import { hasCustomParts, hasSkinRole, renderPart, type PartProps } from './parts'
import {
  formatProgress,
  progressAttributes,
  progressShare,
  progressState,
  type ProgressRootProps,
  type ProgressState,
} from './progressTypes'
import { systemControls } from './systemControls'

// web: Base UI's parts. the Root is the `progressbar` that assistive tech reads,
// named by the Label; the Indicator fills the Track by the share of the range,
// and takes no width while the length is unknown, so the app animates it.

export type { ProgressRootProps, ProgressState, ProgressStatus } from './progressTypes'

type ProgressContextValue = {
  native: boolean
  label: string | undefined
  state: ProgressState
  formatted: string
  labelId: string | undefined
  setLabelId: (id: string | undefined) => void
}

const ProgressContext = createContext<ProgressContextValue | null>(null)

function useProgress(part: string) {
  const progress = use(ProgressContext)
  if (!progress) throw new Error(`Progress.${part} must be inside Progress.Root`)
  return progress
}

export function Root({
  value,
  min = 0,
  max = 100,
  format,
  locale,
  children,
  'aria-label': label,
  ...props
}: ProgressRootProps): ReactElement {
  const skin = use(SkinContext)
  const [labelId, setLabelId] = useState<string>()
  const state = useMemo(() => progressState(value, min, max), [value, min, max])
  const formatted = formatProgress(value, { min, max, format, locale })
  const native =
    !!systemControls.Progress &&
    !props.render &&
    !hasSkinRole(children, skin, props.skin ?? 'progress')
  const context = useMemo(
    () => ({ state, formatted, labelId, setLabelId, native, label }),
    [state, formatted, labelId, native, label],
  )
  return (
    <ProgressContext value={context}>
      {renderPart(
        'div',
        state,
        {
          ...progressAttributes(state),
          role: 'progressbar',
          'aria-valuemin': min,
          'aria-valuemax': max,
          'aria-valuenow': value ?? undefined,
          'aria-valuetext': formatted || undefined,
          'aria-label': label,
          'aria-labelledby': labelId,
          children,
        },
        props,
        'progress',
      )}
    </ProgressContext>
  )
}

export function Track(props: PartProps<ProgressState>): ReactElement {
  const { state, native, label } = useProgress('Track')
  const NativeProgress = systemControls.Progress
  if (
    NativeProgress &&
    native &&
    !props.render &&
    !hasCustomParts(props.children, [Indicator])
  ) {
    const value =
      state.value === null ? null : progressShare(state.value, state.min, state.max)
    return renderPart(
      'div',
      state,
      progressAttributes(state),
      {
        ...props,
        children: <NativeProgress value={value} label={label} />,
      },
      'progress.track',
    )
  }
  return renderPart(
    'div',
    state,
    { ...progressAttributes(state), style: { overflow: 'hidden' } },
    props,
    'progress.track',
  )
}

export function Indicator(props: PartProps<ProgressState>): ReactElement {
  const { state } = useProgress('Indicator')
  const share =
    state.value === null ? undefined : progressShare(state.value, state.min, state.max)
  return renderPart(
    'div',
    state,
    {
      ...progressAttributes(state),
      style:
        share === undefined ? undefined : { width: `${share * 100}%`, height: '100%' },
    },
    props,
    'progress.indicator',
  )
}

export function Label({ id, ...props }: PartProps<ProgressState>): ReactElement {
  const { state, setLabelId } = useProgress('Label')
  const generated = useId()
  const labelId = id ?? generated
  // the root reads its name from the label's id while the label is mounted
  useLayoutEffect(() => {
    setLabelId(labelId)
    return () => setLabelId(undefined)
  }, [labelId, setLabelId])
  return renderPart(
    'span',
    state,
    { ...progressAttributes(state), id: labelId },
    props,
    'progress.label',
  )
}

export function Value({
  children,
  ...props
}: Omit<PartProps<ProgressState>, 'children'> & {
  children?: (formatted: string, value: number | null) => ReactNode
}): ReactElement {
  const { state, formatted } = useProgress('Value')
  return renderPart(
    'span',
    state,
    {
      ...progressAttributes(state),
      'aria-hidden': true,
      children: children ? children(formatted, state.value) : formatted,
    },
    props,
    'progress.value',
  )
}
