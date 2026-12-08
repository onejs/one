import {
  useCallback,
  useId,
  useLayoutEffect,
  useMemo,
  useState,
  type ReactElement,
} from 'react'
import { FieldsetContext, useFieldsetPart } from './fieldsetContext'
import { renderPart, stateAttributes, type PartProps } from './parts'

// Base UI's Fieldset, a `fieldset` named by its Legend, which is a `div`
// so it lays out like any element. `disabled` disables the native controls
// inside, as the element does, and every Field inside.

export type FieldsetState = { disabled: boolean }
export type FieldsetRootProps = PartProps<FieldsetState> & { disabled?: boolean }

export function Root({ disabled = false, ...props }: FieldsetRootProps): ReactElement {
  const [legendId, setLegendId] = useState<string>()
  const registerLegend = useCallback((id: string) => {
    setLegendId(id)
    return () => setLegendId((current) => (current === id ? undefined : current))
  }, [])
  const context = useMemo(
    () => ({ disabled, registerLegend }),
    [disabled, registerLegend],
  )
  return (
    <FieldsetContext value={context}>
      {renderPart(
        'fieldset',
        { disabled },
        {
          ...stateAttributes({ disabled }),
          'aria-labelledby': legendId,
          disabled,
        },
        props,
        'fieldset',
      )}
    </FieldsetContext>
  )
}

export function Legend({ id, ...props }: PartProps<FieldsetState>): ReactElement {
  const fieldset = useFieldsetPart('Legend')
  const generated = useId()
  const legendId = id ?? generated
  const { registerLegend, disabled } = fieldset
  useLayoutEffect(() => registerLegend(legendId, undefined), [registerLegend, legendId])
  return renderPart(
    'div',
    { disabled },
    { ...stateAttributes({ disabled }), id: legendId },
    props,
    'fieldset.legend',
  )
}
