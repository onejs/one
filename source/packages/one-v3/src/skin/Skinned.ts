import { renderPart, stateAttributes, type PartProps } from '../ui/parts'
import type { Value } from '../platform/valueContract'
import type { ReactElement } from 'react'

type SkinnedValue = string | number | boolean | undefined
export type SkinnedState = Record<
  string,
  SkinnedValue | Pick<Value<SkinnedValue>, 'get' | 'subscribe'>
>

const EMPTY_STATE: SkinnedState = Object.freeze({})
const EMPTY_DATA_ATTRIBUTES: Record<`data-${string}`, string> = Object.freeze({})

// a plain element with a skin role, publishing the app's state for the skin;
// numbers reach strips, booleans and strings become data attributes
export function Skinned({
  as = 'div',
  state,
  ...props
}: PartProps<SkinnedState> & {
  as?: string
  skin: string
  state?: SkinnedState
}): ReactElement {
  if (!state) return renderPart(as, EMPTY_STATE, EMPTY_DATA_ATTRIBUTES, props)
  const attributes: Record<string, string | boolean | undefined> = {}
  let hasAttributes = false
  for (const [key, value] of Object.entries(state)) {
    if (typeof value === 'string' || typeof value === 'boolean') {
      attributes[key] = value
      hasAttributes = true
    }
  }
  return renderPart(
    as,
    state,
    hasAttributes ? stateAttributes(attributes) : EMPTY_DATA_ATTRIBUTES,
    props,
  )
}
