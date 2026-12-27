import {
  parseShortcut,
  roles,
  shortcutText,
  standardMenus,
  type Command,
  type CommandRole,
  type CommandTable,
  type MenuDeclaration,
  type MenuItem,
  type Shortcut,
} from './definitions'
import { listenForCommandKeys } from './keyboard'

type FocusTarget = { readonly parentElement: FocusTarget | null }
type Scope = 'window' | 'app' | { readonly current: object | null }

export type CommandOptions = { scope?: Scope; enabled?: boolean; checked?: boolean }

type CommandState = {
  id: string
  label: string
  role?: CommandRole
  shortcut?: Shortcut
  enabled: boolean
  checked?: boolean
}

type Handler = CommandOptions & { run(): unknown }
type ResolvedCommand = Omit<CommandState, 'enabled' | 'checked'>
type RoleHandler = (
  role: CommandRole,
  perform: boolean,
  target?: FocusTarget | null,
) => boolean
type Listener = () => void

declare global {
  var peachReadCommands:
    | ((
        window?: string,
        kind?: string,
      ) => {
        commands: CommandState[]
        menu: MenuDeclaration
      })
    | undefined
  var peachRunCommand: ((id: string, window?: string) => boolean) | undefined
  var peachCommandRole:
    | ((role: CommandRole, perform: boolean, window?: string) => boolean)
    | undefined
  var peachCommandShortcuts: (() => CommandState[]) | undefined
  var peachCommandStateChanged: (() => void) | undefined
  function __peachCall(
    op: 'setCommandKeyHandler',
    handler: (key: string, modifiers: number) => boolean,
  ): void
  function __peachCall(op: 'commandsChanged', structure: number, snapshot: string): void
  function __peachCall(
    op: 'commandRole',
    role: CommandRole,
    perform: number,
    window?: string,
  ): boolean
}

const EMPTY: readonly ResolvedCommand[] = []
type CommandConfig = {
  commands: readonly ResolvedCommand[]
  menu: MenuDeclaration
  windowMenus: ReadonlyMap<string, MenuDeclaration>
  appleKeys: boolean
}
const emptyConfig: CommandConfig = {
  commands: EMPTY,
  menu: [],
  windowMenus: new Map(),
  appleKeys: false,
}
let config = emptyConfig
let revision = 0
const listeners = new Set<Listener>()
const handlers = new Map<string, Map<object, { window: string; handler: Handler }>>()
const windows = new Map<string, () => FocusTarget | null>()
let webRoles: RoleHandler | undefined
let notifyHost: ((structure: boolean) => void) | undefined
let attachKeys: (() => () => void) | undefined
let focusScheduled = false

function commandFocusChanged() {
  if (!focusScheduled) {
    focusScheduled = true
    queueMicrotask(() => {
      focusScheduled = false
      commandsChanged()
    })
  }
}

export const readCommandRevision = () => revision

export function subscribeCommands(listener: Listener) {
  listeners.add(listener)
  return () => void listeners.delete(listener)
}

export function commandsChanged(structure = false) {
  ++revision
  for (const listener of listeners) listener()
  notifyHost?.(structure)
}

function addCommandWindow(id: string, readFocus: () => FocusTarget | null) {
  windows.set(id, readFocus)
  return () => {
    windows.delete(id)
    commandsChanged()
  }
}

export function attachCommandFocus(
  id: string,
  root: {
    readonly activeElement: FocusTarget | null
    subscribeFocus(listener: Listener): () => void
  },
) {
  const detach = addCommandWindow(id, () => root.activeElement)
  const stop = root.subscribeFocus(commandFocusChanged)
  const stopKeys = attachKeys?.()
  return () => {
    stopKeys?.()
    stop()
    detach()
  }
}

export function setCommandHandler(
  id: string,
  token: object,
  window: string,
  handler: Handler,
) {
  let group = handlers.get(id)
  if (!group) handlers.set(id, (group = new Map()))
  group.set(token, { window, handler })
  commandsChanged()
}

export function removeCommandHandler(id: string, token: object) {
  const group = handlers.get(id)
  if (!group?.delete(token)) return
  if (!group.size) handlers.delete(id)
  commandsChanged()
}

// like a responder that does not validate the action, a disabled handler passes the
// command on to the next one that can perform it; it still answers when none can
function resolveHandler(id: string, window: string, target?: FocusTarget | null) {
  return pickHandler(id, window, target, true) ?? pickHandler(id, window, target, false)
}

function pickHandler(
  id: string,
  window: string,
  target: FocusTarget | null | undefined,
  enabledOnly: boolean,
) {
  const group = handlers.get(id)
  if (!group) return undefined
  let app: Handler | undefined
  let local: Handler | undefined
  let match: Handler | undefined
  let closest = Infinity
  const focus = target === undefined ? windows.get(window)?.() : target
  for (const registration of group.values()) {
    const { handler } = registration
    if (enabledOnly && handler.enabled === false) continue
    const scope = handler.scope ?? 'window'
    if (scope === 'app') app = handler
    else if (registration.window === window) {
      if (scope === 'window') local = handler
      else {
        if (!scope.current) continue
        let depth = 0
        for (let at = focus; at && depth <= closest; at = at.parentElement, ++depth) {
          if (at !== scope.current) continue
          match = handler
          closest = depth
          break
        }
      }
    }
  }
  return match ?? local ?? app
}

const roleState = (
  role: CommandRole,
  perform: boolean,
  window: string,
  target?: FocusTarget | null,
) =>
  globalThis.peachCommandRole?.(role, perform, window) ??
  webRoles?.(role, perform, target) ??
  false

export function readCommand(id: string, window: string, target?: FocusTarget | null) {
  const command = config.commands.find((entry) => entry.id === id)
  if (!command) return undefined
  const handler = command.role ? undefined : resolveHandler(id, window, target)
  return {
    ...command,
    enabled: command.role
      ? roleState(command.role, false, window, target)
      : !!handler && handler.enabled !== false,
    checked: handler?.checked,
  }
}

// the chord as this platform's menus print it
export const readShortcutText = (shortcut: Shortcut) =>
  shortcutText(shortcut, config.appleKeys)

export function runCommand(id: string, window: string, target?: FocusTarget | null) {
  const command = config.commands.find((entry) => entry.id === id)
  if (!command) return false
  if (command.role) return roleState(command.role, true, window, target)
  const handler = resolveHandler(id, window, target)
  if (!handler || handler.enabled === false) return false
  handler.run()
  return true
}

export function configureCommands(
  commands: CommandTable,
  menu: MenuDeclaration,
  appleKeys: boolean,
  windowMenus?: Readonly<Record<string, MenuDeclaration>>,
) {
  function resolve(id: string, command: Command): ResolvedCommand {
    const role = command.role && roles[command.role]
    const label = command.label ?? (role && role.label)
    if (!label) throw new Error(`Command "${id}" needs a label or a role`)
    const shortcut =
      command.shortcut ??
      (role && 'shortcut' in role && (appleKeys || command.role !== 'toggleFullScreen')
        ? role.shortcut
        : undefined)
    return {
      id,
      label,
      role: command.role,
      shortcut: shortcut ? parseShortcut(shortcut, appleKeys) : undefined,
    }
  }
  const definitions = new Map(
    Object.entries(commands).map(([id, command]) => [id, resolve(id, command)]),
  )
  const resolveItems = (items: readonly MenuItem[]): MenuItem[] =>
    items.flatMap((entry): MenuItem[] => {
      if (typeof entry !== 'string') {
        return [{ label: entry.label, items: resolveItems(entry.items) }]
      }
      if (entry === '-' || definitions.has(entry)) return [entry]
      if (!Object.hasOwn(standardMenus, entry))
        throw new Error(`Unknown menu command: ${entry}`)
      return standardMenus[entry].map((role) => {
        const standard = `standard:${role}`
        if (!definitions.has(standard))
          definitions.set(standard, resolve(standard, { role }))
        return standard
      })
    })
  const resolveMenu = (declaration: MenuDeclaration): MenuDeclaration =>
    declaration.map(({ label, items }) => ({
      label,
      items: resolveItems(items),
    }))
  const groups = resolveMenu(menu)
  const byKind = new Map(
    Object.entries(windowMenus ?? {}).map(([kind, entries]) => {
      const merged = new Map(menu.map((group) => [group.label, group]))
      for (const group of entries) merged.set(group.label, group)
      return [kind, resolveMenu(Array.from(merged.values()))]
    }),
  )
  config = {
    commands: Array.from(definitions.values()),
    menu: groups,
    windowMenus: byKind,
    appleKeys,
  }
  commandsChanged(true)
}

export function runShortcut(key: string, modifiers: number) {
  for (const command of config.commands) {
    const shortcut = command.shortcut
    if (command.role || shortcut?.key !== key || shortcut.modifiers !== modifiers)
      continue
    if (runCommand(command.id, 'main')) return true
  }
  return false
}

export function installNativeCommands(
  platform: 'ios' | 'macos' | 'android' | 'linux' | 'windows',
) {
  globalThis.peachReadCommands = (window = 'main', kind = '') => ({
    commands: config.commands.flatMap(({ id }) => readCommand(id, window) ?? []),
    menu: config.windowMenus.get(kind) ?? config.menu,
  })
  globalThis.peachRunCommand = (id, window = 'main') => runCommand(id, window)
  if (process.env.ONE_PLATFORM === 'windows')
    attachKeys = () => listenForCommandKeys(runShortcut)
  if (platform === 'android') {
    __peachCall('setCommandKeyHandler', runShortcut)
    globalThis.peachCommandShortcuts = () =>
      config.commands.flatMap(({ id, role, shortcut }) => {
        if (role || !shortcut) return []
        const command = readCommand(id, 'main')
        return command?.enabled ? [command] : []
      })
    globalThis.peachCommandStateChanged = commandFocusChanged
  }
  if (platform === 'ios' || platform === 'linux')
    notifyHost = (structure) => {
      const snapshot = globalThis.peachReadCommands?.()
      __peachCall('commandsChanged', Number(structure), JSON.stringify(snapshot))
    }
  if (platform === 'linux')
    globalThis.peachCommandRole = (role, perform, window) =>
      __peachCall('commandRole', role, Number(perform), window)
  if (platform === 'ios' || platform === 'android' || platform === 'windows')
    globalThis.peachCommandRole = (role, perform) =>
      __peachCall('commandRole', role, Number(perform))
}

export function configureWebCommands(
  commands: CommandTable,
  readFocus: () => FocusTarget | null,
  appleKeys: boolean,
  roles: RoleHandler,
) {
  const detach = addCommandWindow('main', readFocus)
  configureCommands(commands, [], appleKeys)
  webRoles = roles
  return () => {
    webRoles = undefined
    config = emptyConfig
    detach()
  }
}
