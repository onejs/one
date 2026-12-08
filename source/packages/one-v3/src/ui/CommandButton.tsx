import { shortcutLabel } from '../commands/definitions'
import { useCommandAction, useCommandState } from '../commands/react'
import { Button, type ButtonProps } from './Button.tsx'

export function CommandButton({
  command,
  children,
  disabled,
  onClick,
  ...props
}: ButtonProps & { command: string }) {
  const state = useCommandState(command)
  const run = useCommandAction()
  return (
    <Button
      {...props}
      disabled={disabled || !state?.enabled}
      aria-pressed={state?.checked}
      aria-keyshortcuts={state?.shortcut && shortcutLabel(state.shortcut)}
      onMouseDown={(event) => {
        props.onMouseDown?.(event)
        if (event.button === 0) event.preventDefault()
      }}
      onClick={(event) => {
        onClick?.(event)
        if (!event.defaultPrevented) run(command)
      }}
    >
      {children ?? state?.label}
    </Button>
  )
}
