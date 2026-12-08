export type CommandRole =
  | 'undo'
  | 'redo'
  | 'cut'
  | 'copy'
  | 'paste'
  | 'pasteAndMatchStyle'
  | 'delete'
  | 'selectAll'
  | 'close'
  | 'minimize'
  | 'zoom'
  | 'toggleFullScreen'
  | 'bringAllToFront'
  | 'about'
  | 'settings'
  | 'hide'
  | 'hideOthers'
  | 'showAll'
  | 'quit'

export type Command = {
  label?: string
  shortcut?: string
  role?: CommandRole
}

export type CommandTable = Readonly<Record<string, Command>>
export type MenuItem =
  | string
  | { readonly label: string; readonly items: readonly MenuItem[] }
export type MenuDeclaration = readonly {
  label: string
  items: readonly MenuItem[]
}[]

export function defineCommands<const T extends CommandTable>(commands: T): T {
  return commands
}

export function defineMenu<const T extends MenuDeclaration>(menu: T): T {
  return menu
}

export const roles = {
  undo: { label: 'Undo', shortcut: 'Mod+Z' },
  redo: { label: 'Redo', shortcut: 'Mod+Shift+Z' },
  cut: { label: 'Cut', shortcut: 'Mod+X' },
  copy: { label: 'Copy', shortcut: 'Mod+C' },
  paste: { label: 'Paste', shortcut: 'Mod+V' },
  pasteAndMatchStyle: { label: 'Paste and Match Style', shortcut: 'Mod+Alt+Shift+V' },
  delete: { label: 'Delete' },
  selectAll: { label: 'Select All', shortcut: 'Mod+A' },
  close: { label: 'Close', shortcut: 'Mod+W' },
  minimize: { label: 'Minimize', shortcut: 'Mod+M' },
  zoom: { label: 'Zoom' },
  toggleFullScreen: { label: 'Enter Full Screen', shortcut: 'Ctrl+Mod+F' },
  bringAllToFront: { label: 'Bring All to Front' },
  about: { label: 'About' },
  settings: { label: 'Settings…', shortcut: 'Mod+,' },
  hide: { label: 'Hide', shortcut: 'Mod+H' },
  hideOthers: { label: 'Hide Others', shortcut: 'Mod+Alt+H' },
  showAll: { label: 'Show All' },
  quit: { label: 'Quit', shortcut: 'Mod+Q' },
} satisfies Record<CommandRole, Command>

export const standardMenus: Record<string, readonly CommandRole[]> = {
  'standard:edit': [
    'undo',
    'redo',
    'cut',
    'copy',
    'paste',
    'pasteAndMatchStyle',
    'delete',
    'selectAll',
  ],
  'standard:close': ['close'],
  'standard:view': ['toggleFullScreen'],
  'standard:window': ['minimize', 'zoom', 'bringAllToFront'],
}

export type Shortcut = { key: string; modifiers: number }

// whether this browser's keyboard has a command key, so Mod means Meta
export function appleKeyboard() {
  return /Mac|iPhone|iPad|iPod/.test(navigator.platform)
}

// parsed keys are lowercase; print them as KeyboardEvent.key names: ArrowUp, PageDown, F5, K
const keyName = (key: string) =>
  key === ' ' ? 'Space' : key.replace(/^.|(?<=^(?:arrow|page))./g, (c) => c.toUpperCase())

export function shortcutLabel({ key, modifiers }: Shortcut) {
  return [
    ...(modifiers & 2 ? ['Control'] : []),
    ...(modifiers & 4 ? ['Alt'] : []),
    ...(modifiers & 1 ? ['Shift'] : []),
    ...(modifiers & 8 ? ['Meta'] : []),
    keyName(key),
  ].join('+')
}

const APPLE_KEYS: Record<string, string> = {
  arrowup: '↑',
  arrowdown: '↓',
  arrowleft: '←',
  arrowright: '→',
  enter: '↩',
  backspace: '⌫',
  delete: '⌦',
  escape: '⎋',
  tab: '⇥',
}

// the chord as the platform's own menus print it: ⌃⌥⇧⌘K on apple, Ctrl+Alt+Shift+K elsewhere
export function shortcutText({ key, modifiers }: Shortcut, apple: boolean) {
  const name = keyName(key)
  if (apple)
    return [
      ...(modifiers & 2 ? ['⌃'] : []),
      ...(modifiers & 4 ? ['⌥'] : []),
      ...(modifiers & 1 ? ['⇧'] : []),
      ...(modifiers & 8 ? ['⌘'] : []),
      APPLE_KEYS[key] ?? name,
    ].join('')
  return [
    ...(modifiers & 2 ? ['Ctrl'] : []),
    ...(modifiers & 4 ? ['Alt'] : []),
    ...(modifiers & 1 ? ['Shift'] : []),
    ...(modifiers & 8 ? ['Meta'] : []),
    name,
  ].join('+')
}

export function parseShortcut(spec: string, appleKeys: boolean): Shortcut {
  const parts = spec.split('+').map((part) => part.trim().toLowerCase())
  const key = parts.pop()
  if (!key) throw new Error(`Invalid command shortcut: ${spec}`)
  const modifiers: Record<string, number> = {
    shift: 1,
    ctrl: 2,
    alt: 4,
    meta: 8,
    mod: appleKeys ? 8 : 2,
  }
  let flags = 0
  for (const part of parts) {
    const bit = modifiers[part]
    if (!bit || flags & bit) throw new Error(`Invalid command shortcut: ${spec}`)
    flags |= bit
  }
  return { key: key === 'space' ? ' ' : key, modifiers: flags }
}
