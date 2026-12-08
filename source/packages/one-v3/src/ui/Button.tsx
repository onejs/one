import { renderPart, type PartProps } from './parts'
import type { KeyboardEvent, ReactElement, SyntheticEvent } from 'react'

// web: Base UI's Button. a `button` that, with `focusableWhenDisabled`, stays
// in the tab order while disabled (`aria-disabled`) and takes no press, so
// focus is not lost when an action disables it. with `nativeButton={false}`
// it renders another element (by `render`) as a button: the role, a tab stop,
// and Enter and Space presses.

type ButtonState = { disabled: boolean }
export type ButtonProps = PartProps<ButtonState> & {
  disabled?: boolean
  focusableWhenDisabled?: boolean
  nativeButton?: boolean
}

const ENABLED_STATE: ButtonState = { disabled: false }
const DISABLED_STATE: ButtonState = { disabled: true }
const DISABLED_ATTRIBUTES = { 'data-disabled': '' } as const

function preventSoftClick(event: SyntheticEvent) {
  event.preventDefault()
  event.stopPropagation()
}

// a Space presses only the element it went down on, not one focus moved to
// before its release
const spaceDown = new WeakSet<Element>()

function handleNonNativeKeyDownEnabled(event: KeyboardEvent<HTMLElement>) {
  if (event.target !== event.currentTarget) return
  if (event.key === 'Enter' || event.key === ' ') event.preventDefault()
  if (event.key === 'Enter') event.currentTarget.click()
  if (event.key === ' ') spaceDown.add(event.currentTarget)
}

function handleNonNativeKeyDownDisabled(event: KeyboardEvent<HTMLElement>) {
  if (event.target !== event.currentTarget) return
  if (event.key === 'Enter' || event.key === ' ') event.preventDefault()
}

function handleNonNativeKeyUpEnabled(event: KeyboardEvent<HTMLElement>) {
  if (event.target !== event.currentTarget) return
  if (event.key === ' ' && spaceDown.delete(event.currentTarget))
    event.currentTarget.click()
}

export function Button({
  disabled = false,
  focusableWhenDisabled = false,
  nativeButton = true,
  ...props
}: ButtonProps): ReactElement {
  const soft = disabled && (focusableWhenDisabled || !nativeButton)
  return renderPart(
    'button',
    disabled ? DISABLED_STATE : ENABLED_STATE,
    {
      ...(disabled ? DISABLED_ATTRIBUTES : undefined),
      ...(nativeButton
        ? { type: 'button', disabled: disabled && !focusableWhenDisabled }
        : {
            role: 'button',
            tabIndex: disabled && !focusableWhenDisabled ? -1 : 0,
            onKeyDown: disabled
              ? handleNonNativeKeyDownDisabled
              : handleNonNativeKeyDownEnabled,
            onKeyUp: disabled ? undefined : handleNonNativeKeyUpEnabled,
          }),
      ...(soft ? { 'aria-disabled': true, onClickCapture: preventSoftClick } : undefined),
    },
    props,
    'button',
  )
}
