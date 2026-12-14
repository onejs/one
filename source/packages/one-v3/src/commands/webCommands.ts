import { appleKeyboard, type CommandRole, type CommandTable } from './definitions'
import { commandsChanged, configureWebCommands, runShortcut } from './runtime'

const punctuation: Readonly<Record<string, string>> = {
  Backquote: '`',
  Backslash: '\\',
  BracketLeft: '[',
  BracketRight: ']',
  Comma: ',',
  Equal: '=',
  Minus: '-',
  Period: '.',
  Quote: "'",
  Semicolon: ';',
  Slash: '/',
  Space: ' ',
}

function physicalKey(code: string) {
  if (/^(?:Key[A-Z]|Digit[0-9])$/.test(code)) return code.at(-1)?.toLowerCase()
  if (Object.hasOwn(punctuation, code)) return punctuation[code]
  if (
    /^(?:Arrow(?:Up|Down|Left|Right)|Home|End|PageUp|PageDown|Escape|Delete|Backspace|Tab|Enter|F(?:[1-9]|1[0-2]))$/.test(
      code,
    )
  )
    return code.toLowerCase()
}

function isTextTarget(target: unknown): target is HTMLElement {
  if (target instanceof HTMLInputElement)
    return /^(?:text|search|url|tel|email|password|number)$/.test(target.type)
  return (
    target instanceof HTMLTextAreaElement ||
    (target instanceof HTMLElement && target.isContentEditable)
  )
}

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
  const keydown = (event: KeyboardEvent) => {
    // a held chord repeats its command, as appkit repeats a menu's key equivalent
    if (event.defaultPrevented || event.isComposing) return
    // a text field keeps the keys it types and moves with, as native fields do; an escape
    // it leaves alone travels on to the window, like appkit's cancelOperation:
    const target = event.target
    if (
      event.code !== 'Escape' &&
      !event.ctrlKey &&
      !event.metaKey &&
      !event.altKey &&
      (isTextTarget(target) || target instanceof HTMLSelectElement)
    )
      return
    const key = physicalKey(event.code)
    if (!key) return
    const flags =
      Number(event.shiftKey) |
      (Number(event.ctrlKey) << 1) |
      (Number(event.altKey) << 2) |
      (Number(event.metaKey) << 3)
    if (runShortcut(key, flags)) event.preventDefault()
  }
  const focusChanged = () => commandsChanged()
  document.addEventListener('focusin', focusChanged)
  document.addEventListener('focusout', focusChanged)
  window.addEventListener('keydown', keydown)
  return () => {
    document.removeEventListener('focusin', focusChanged)
    document.removeEventListener('focusout', focusChanged)
    window.removeEventListener('keydown', keydown)
    detach()
  }
}
