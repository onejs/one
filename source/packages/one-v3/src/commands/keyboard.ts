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

export function isTextTarget(target: unknown): target is HTMLElement {
  if (target instanceof HTMLInputElement) {
    const type =
      process.env.ONE_PLATFORM === 'windows'
        ? target.getAttribute('type') || 'text'
        : target.type
    return /^(?:text|search|url|tel|email|password|number)$/i.test(type)
  }
  return (
    target instanceof HTMLTextAreaElement ||
    (target instanceof HTMLElement && target.isContentEditable)
  )
}

export function listenForCommandKeys(
  runShortcut: (key: string, modifiers: number) => boolean,
) {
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
      (isTextTarget(target) ||
        (target instanceof HTMLElement && target.tagName === 'SELECT'))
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
  window.addEventListener('keydown', keydown)
  return () => window.removeEventListener('keydown', keydown)
}
