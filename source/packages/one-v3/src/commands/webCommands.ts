import { appleKeyboard, type CommandRole, type CommandTable } from './definitions'
import { isTextTarget, listenForCommandKeys } from './keyboard'
import { commandsChanged, configureWebCommands, runShortcut } from './runtime'

function isPasteTarget(target: unknown): target is HTMLElement {
  return isTextTarget(target) && !target.matches(':disabled, [readonly]')
}

const editing: Partial<Record<CommandRole, string>> = {
  undo: 'undo',
  redo: 'redo',
  cut: 'cut',
  copy: 'copy',
  delete: 'delete',
  selectAll: 'selectAll',
}

const ESCAPE_CLOSES =
  '[popover=""]:popover-open,[popover="auto"]:popover-open,dialog:modal'

export function installWebCommands(commands: CommandTable) {
  const detach = configureWebCommands(
    commands,
    () => document.activeElement,
    appleKeyboard(),
    (role, perform, target = document.activeElement) => {
      if (role === 'paste' || role === 'pasteAndMatchStyle') {
        const clipboard = navigator.clipboard
        if (!clipboard || !isPasteTarget(target)) return false
        if (perform) {
          void clipboard.readText().then(
            (text) => {
              if (!text || !target.isConnected || !isPasteTarget(target)) return
              const data = new DataTransfer()
              data.setData('text/plain', text)
              if (
                !target.dispatchEvent(
                  new ClipboardEvent('paste', {
                    clipboardData: data,
                    bubbles: true,
                    cancelable: true,
                    composed: true,
                  }),
                )
              )
                return
              target.focus({ preventScroll: true })
              document.execCommand('insertText', false, text)
            },
            () => {},
          )
        }
        return true
      }
      const action = editing[role]
      return (
        !!action &&
        (perform ? document.execCommand(action) : document.queryCommandEnabled(action))
      )
    },
  )
  const focusChanged = () => commandsChanged()
  document.addEventListener('focusin', focusChanged)
  document.addEventListener('focusout', focusChanged)
  // the browser closes an open popup on an Escape nothing prevented, so that one is the popup's
  const stopKeys = listenForCommandKeys(
    (key, modifiers) =>
      (key !== 'escape' || !document.querySelector(ESCAPE_CLOSES)) &&
      runShortcut(key, modifiers),
  )
  return () => {
    document.removeEventListener('focusin', focusChanged)
    document.removeEventListener('focusout', focusChanged)
    stopKeys()
    detach()
  }
}
