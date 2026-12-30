import {
  flushSyncWork,
  runWithDiscreteEventPriority,
} from '@one/runtime/web/react-client'
import {
  createContext,
  isValidElement,
  use,
  useCallback,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  useSyncExternalStore,
  type ReactNode,
} from 'react'
import { CommandWindow } from '../commands/react'
import {
  readCommand,
  readCommandRevision,
  runCommand,
  subscribeCommands,
} from '../commands/runtime'
import { changeDetails } from './primitives/changeDetails'
import type { MenuOpenChangeReason } from './menuContext'
import type {
  MenuArrowProps,
  MenuCheckboxItemProps,
  MenuGroupProps,
  MenuItemIconProps,
  MenuItemIndicatorProps,
  MenuItemProps,
  MenuItemSubtitleProps,
  MenuPopupProps,
  MenuRadioGroupProps,
  MenuRadioItemProps,
  MenuRootProps,
  MenuSubmenuRootProps,
  MenuSubmenuTriggerProps,
} from './menuTypes'
import type { ContextMenuItem } from './nativeMenuTypes'

// the system draws, places and dismisses the menu, so the parts are data: Item is
// an action, CheckboxItem and RadioItem are checkmarked actions, Group and RadioGroup
// are inline sections, a Separator starts a new inline section. each part registers
// with the part it renders inside, so parts work from inside any component, as on
// web, and Popup renders them out of view. the menu cannot be closed from code, so
// actionsRef does nothing.

type ItemProps = Omit<MenuItemProps, 'onClick'> & { onClick?: () => void }
type Part =
  | { kind: 'root'; props: { children?: ReactNode } }
  | { kind: 'popup'; props: MenuPopupProps }
  | { kind: 'item'; props: ItemProps }
  | { kind: 'checkbox'; props: MenuCheckboxItemProps }
  | { kind: 'radioGroup'; props: MenuRadioGroupProps }
  | { kind: 'radio'; props: MenuRadioItemProps }
  | { kind: 'group'; props: MenuGroupProps }
  | { kind: 'groupLabel'; props: MenuGroupProps }
  | { kind: 'separator'; props: MenuGroupProps }
  | { kind: 'submenu'; props: MenuSubmenuRootProps }
  | { kind: 'submenuTrigger'; props: MenuSubmenuTriggerProps }
  | { kind: 'icon'; props: MenuItemIconProps }
  | { kind: 'subtitle'; props: MenuItemSubtitleProps }
type Kind = Part['kind']
type PartOf<K extends Kind> = Extract<Part, { kind: K }>
type PartNode = { part: Part; children: PartNode[] }

// the registered parts, which the trigger reads as a store
type MenuTree = {
  root: PartNode
  mounted: boolean
  revision: number
  listeners: Set<() => void>
  // a part mounted after the first commit would land last among its siblings, so
  // every part registers again, in tree order, in one commit
  reorder: () => void
}

type Handlers = Map<string, () => void>
type MenuRoot = Pick<MenuRootProps, 'onOpenChange' | 'onOpenChangeComplete'> & {
  tree: MenuTree
  generation: number
}

const RootContext = createContext<MenuRoot | null>(null)
const ParentContext = createContext<PartNode | null>(null)
const OutOfViewContext = createContext(false)
const outOfView = { display: 'none' } as const
const noopSubscribe = () => () => {}
const zeroRevision = () => 0

// the store changes only here, from effects
function changed(tree: MenuTree) {
  tree.revision++
  for (const listener of tree.listeners) listener()
}

function register(tree: MenuTree, parent: PartNode, node: PartNode, late: boolean) {
  parent.children.push(node)
  if (late) tree.reorder()
  changed(tree)
  return () => {
    parent.children.splice(parent.children.indexOf(node), 1)
    changed(tree)
  }
}

function itemDisplayEqual(a: ItemParts, b: ItemParts) {
  return (
    a.label === b.label &&
    a.disabled === b.disabled &&
    a.closeOnClick === b.closeOnClick &&
    (a.label !== undefined || textOf(a.children).trim() === textOf(b.children).trim())
  )
}

function partDescriptorEqual(prev: Part, next: Part): boolean {
  if (prev.props === next.props && prev.kind === next.kind) return true
  if (prev.kind === 'item' && next.kind === 'item') {
    return (
      prev.props.destructive === next.props.destructive &&
      prev.props.command === next.props.command &&
      itemDisplayEqual(prev.props, next.props)
    )
  }
  if (prev.kind === 'checkbox' && next.kind === 'checkbox') {
    return (
      prev.props.checked === next.props.checked &&
      itemDisplayEqual(prev.props, next.props)
    )
  }
  if (prev.kind === 'radioGroup' && next.kind === 'radioGroup') {
    return prev.props.value === next.props.value
  }
  if (prev.kind === 'radio' && next.kind === 'radio') {
    return (
      prev.props.value === next.props.value && itemDisplayEqual(prev.props, next.props)
    )
  }
  if (
    (prev.kind === 'groupLabel' && next.kind === 'groupLabel') ||
    (prev.kind === 'subtitle' && next.kind === 'subtitle')
  ) {
    return textOf(prev.props.children).trim() === textOf(next.props.children).trim()
  }
  if (prev.kind === 'submenuTrigger' && next.kind === 'submenuTrigger') {
    return itemDisplayEqual(prev.props, next.props)
  }
  if (prev.kind === 'icon' && next.kind === 'icon') {
    return prev.props.ios?.name === next.props.ios?.name
  }
  return prev.kind === next.kind
}

function update(tree: MenuTree, node: PartNode, part: Part) {
  const previous = node.part
  node.part = part
  if (!partDescriptorEqual(previous, part)) changed(tree)
}

function markMounted(tree: MenuTree) {
  tree.mounted = true
}

function usePart(part: Part) {
  const root = use(RootContext)
  const parent = use(ParentContext)
  if (!root || !parent) throw new Error('a menu part must be inside its Root')
  const { tree, generation } = root
  const [node] = useState<PartNode>(() => ({ part, children: [] }))
  const registered = useRef(false)
  useLayoutEffect(() => {
    const late = !registered.current && tree.mounted
    registered.current = true
    return register(tree, parent, node, late)
  }, [tree, parent, node, generation])
  useLayoutEffect(() => update(tree, node, part))
  return node
}

function hasMenuCommands(nodes: readonly PartNode[]): boolean {
  return nodes.some(
    ({ part, children }) =>
      (part.kind === 'item' && Boolean(part.props.command)) || hasMenuCommands(children),
  )
}

export function useNativeMenu(label?: ReactNode) {
  const root = use(RootContext)
  if (!root) throw new Error('a menu Trigger must be inside its Root')
  const { tree, onOpenChange, onOpenChangeComplete } = root
  const subscribe = useCallback(
    (listener: () => void) => {
      tree.listeners.add(listener)
      return () => tree.listeners.delete(listener)
    },
    [tree],
  )
  const read = useCallback(() => tree.revision, [tree])
  const revision = useSyncExternalStore(subscribe, read, read)
  const needsCommands = useMemo(() => {
    void revision
    return hasMenuCommands(tree.root.children)
  }, [tree, revision])
  const commandRevision = useSyncExternalStore(
    needsCommands ? subscribeCommands : noopSubscribe,
    needsCommands ? readCommandRevision : zeroRevision,
    zeroRevision,
  )
  const window = use(CommandWindow)
  const built = useMemo(() => {
    void revision
    void commandRevision
    const handlers: Handlers = new Map()
    const popup = find(tree.root, 'popup')
    return {
      menu: {
        title: '',
        children: toItems(popup?.node.children ?? [], '', handlers, window),
      },
      handlers,
    }
  }, [tree, revision, commandRevision, window])
  const latestRef = useRef({
    handlers: built.handlers,
    onOpenChange,
    onOpenChangeComplete,
  })
  useLayoutEffect(() => {
    latestRef.current = {
      handlers: built.handlers,
      onOpenChange,
      onOpenChangeComplete,
    }
  })
  const selected = useRef(false)
  const onEvent = useCallback(
    ({ event, payload }: { event: string; payload: Record<string, unknown> }) => {
      const latest = latestRef.current
      if (event === 'action' && typeof payload.id === 'string') {
        selected.current = true
        latest.handlers.get(payload.id)?.()
      } else if (event === 'willShow') {
        selected.current = false
        if (process.env.VXRN_PLATFORM === 'macos' && latest.onOpenChange) {
          runWithDiscreteEventPriority(() => {
            latest.onOpenChange?.(true, changeDetails('trigger-press'))
          })
          flushSyncWork()
        } else {
          latest.onOpenChange?.(true, changeDetails('trigger-press'))
        }
      } else if (event === 'didShow') {
        latest.onOpenChangeComplete?.(true)
      } else if (event === 'willHide') {
        latest.onOpenChange?.(
          false,
          changeDetails(selected.current ? 'item-press' : 'outside-press'),
        )
      } else if (event === 'didHide') {
        latest.onOpenChangeComplete?.(false)
      }
    },
    [],
  )
  const accessibilityLabel = useMemo(
    () => (label === undefined ? '' : textOf(label)),
    [label],
  )
  return { menu: built.menu, accessibilityLabel, onEvent }
}

export function Root({ children, onOpenChange, onOpenChangeComplete }: MenuRootProps) {
  const [generation, setGeneration] = useState(0)
  const [tree] = useState<MenuTree>(() => ({
    root: { part: { kind: 'root', props: {} }, children: [] },
    mounted: false,
    revision: 0,
    listeners: new Set(),
    reorder: () => setGeneration((current) => current + 1),
  }))
  useLayoutEffect(() => markMounted(tree), [tree])
  const value = useMemo(
    () => ({ tree, generation, onOpenChange, onOpenChangeComplete }),
    [tree, generation, onOpenChange, onOpenChangeComplete],
  )
  return (
    <RootContext value={value}>
      <ParentContext value={tree.root}>{children}</ParentContext>
    </RootContext>
  )
}

// the system menu draws the popup; its parts render out of view to register
export function Popup(props: MenuPopupProps) {
  const node = usePart({ kind: 'popup', props })
  const nested = use(OutOfViewContext)
  const parts = <ParentContext value={node}>{props.children}</ParentContext>
  if (nested) return parts
  return (
    <OutOfViewContext value={true}>
      <div style={outOfView}>{parts}</div>
    </OutOfViewContext>
  )
}

// the system reports a choice with no event, so onClick takes none
export function Item(props: ItemProps) {
  return <Parts node={usePart({ kind: 'item', props })}>{props.children}</Parts>
}

export function CheckboxItem(props: MenuCheckboxItemProps) {
  return <Parts node={usePart({ kind: 'checkbox', props })}>{props.children}</Parts>
}

export function RadioGroup(props: MenuRadioGroupProps) {
  return <Parts node={usePart({ kind: 'radioGroup', props })}>{props.children}</Parts>
}

export function RadioItem(props: MenuRadioItemProps) {
  return <Parts node={usePart({ kind: 'radio', props })}>{props.children}</Parts>
}

// the system menu has no arrow
export function Arrow(_: MenuArrowProps) {
  return null
}

export function Group(props: MenuGroupProps) {
  return <Parts node={usePart({ kind: 'group', props })}>{props.children}</Parts>
}

export function GroupLabel(props: MenuGroupProps) {
  return <Parts node={usePart({ kind: 'groupLabel', props })}>{props.children}</Parts>
}

export function Separator(props: MenuGroupProps) {
  usePart({ kind: 'separator', props })
  return null
}

// a SubmenuRoot is a child menu, titled by its SubmenuTrigger, with its
// Popup's parts as items. UIKit reports no open or close of a child menu
export function SubmenuRoot(props: MenuSubmenuRootProps) {
  return <Parts node={usePart({ kind: 'submenu', props })}>{props.children}</Parts>
}

export function SubmenuTrigger(props: MenuSubmenuTriggerProps) {
  return <Parts node={usePart({ kind: 'submenuTrigger', props })}>{props.children}</Parts>
}

// read by the item as its SF Symbol
export function ItemIcon(props: MenuItemIconProps) {
  usePart({ kind: 'icon', props })
  return null
}

// read by the item, or a GroupLabel, as its subtitle
export function ItemSubtitle(props: MenuItemSubtitleProps) {
  usePart({ kind: 'subtitle', props })
  return null
}

// the system draws its own checkmark
export function RadioItemIndicator(_: MenuItemIndicatorProps) {
  return null
}

export function CheckboxItemIndicator(_: MenuItemIndicatorProps) {
  return null
}

function Parts({ node, children }: { node: PartNode; children: ReactNode }) {
  return <ParentContext value={node}>{children}</ParentContext>
}

function textOf(node: ReactNode): string {
  if (typeof node === 'string' || typeof node === 'number') return String(node)
  if (Array.isArray(node)) return node.map(textOf).join('')
  if (isValidElement<{ children?: ReactNode }>(node) && node.type !== ItemSubtitle)
    return textOf(node.props.children)
  return ''
}

function isKind<K extends Kind>(part: Part, kind: K): part is PartOf<K> {
  return part.kind === kind
}

// the first registered part of a kind under node
function find<K extends Kind>(node: PartNode, kind: K) {
  for (const child of node.children) {
    const { part } = child
    if (isKind(part, kind)) return { node: child, part }
  }
}

type ItemParts = {
  label?: string
  disabled?: boolean
  closeOnClick?: boolean
  children?: ReactNode
}

// an explicit closeOnClick={false} keeps the menu open; otherwise the system decides
function action(
  id: string,
  node: PartNode,
  props: ItemParts,
  extra: { destructive?: boolean; checked?: boolean },
): ContextMenuItem {
  const attributes = []
  if (props.disabled) attributes.push('disabled')
  if (extra.destructive) attributes.push('destructive')
  if (props.closeOnClick === false) attributes.push('keepsMenuPresented')
  const subtitle = find(node, 'subtitle')
  return {
    id,
    title: props.label ?? textOf(props.children).trim(),
    subtitle: subtitle ? textOf(subtitle.part.props.children).trim() : undefined,
    systemImage: find(node, 'icon')?.part.props.ios?.name,
    state: extra.checked === undefined ? undefined : extra.checked ? 'on' : 'off',
    attributes: attributes.length ? attributes : undefined,
  }
}

// ids are index paths, stable across renders and unique within the menu
function toItems(
  nodes: readonly PartNode[],
  path: string,
  handlers: Handlers,
  window: string,
) {
  const sections: ContextMenuItem[][] = [[]]
  nodes.forEach((node, index) => {
    const { part } = node
    const items = sections.at(-1)!
    const id = `${path}${index}`
    if (part.kind === 'item') {
      const { command } = part.props
      const state = command ? readCommand(command, window) : undefined
      handlers.set(id, () => {
        if (!isKind(node.part, 'item')) return
        node.part.props.onClick?.()
        if (node.part.props.command) runCommand(node.part.props.command, window)
      })
      const item = action(
        id,
        node,
        {
          ...part.props,
          disabled: part.props.disabled || (!!command && !state?.enabled),
        },
        { destructive: part.props.destructive, checked: state?.checked },
      )
      if (!item.title && state) item.title = state.label
      items.push(item)
    } else if (part.kind === 'checkbox') {
      const { checked } = part.props
      handlers.set(id, () => {
        if (!isKind(node.part, 'checkbox')) return
        node.part.props.onCheckedChange(
          !node.part.props.checked,
          changeDetails('item-press'),
        )
      })
      items.push(action(id, node, part.props, { checked }))
    } else if (part.kind === 'radioGroup') {
      const { value } = part.props
      const options: ContextMenuItem[] = []
      node.children.forEach((option, optionIndex) => {
        if (!isKind(option.part, 'radio')) return
        const optionId = `${id}.${optionIndex}`
        const optionValue = option.part.props.value
        handlers.set(optionId, () => {
          if (!isKind(node.part, 'radioGroup') || !isKind(option.part, 'radio')) return
          node.part.props.onValueChange(
            option.part.props.value,
            changeDetails('item-press'),
          )
        })
        options.push(
          action(optionId, option, option.part.props, { checked: optionValue === value }),
        )
      })
      items.push({ title: '', inline: true, children: options })
    } else if (part.kind === 'group') {
      const label = find(node, 'groupLabel')
      const subtitle = label && find(label.node, 'subtitle')
      const members = toItems(node.children, `${id}.`, handlers, window)
      const only = members.length === 1 ? members[0] : undefined
      items.push({
        title: label ? textOf(label.part.props.children).trim() : '',
        subtitle: subtitle ? textOf(subtitle.part.props.children).trim() : undefined,
        inline: true,
        // uikit drops the title of an inline menu that holds only another inline menu
        children: only?.inline && !only.title && only.children ? only.children : members,
      })
    } else if (part.kind === 'submenu') {
      const trigger = find(node, 'submenuTrigger')
      const popup = find(node, 'popup')
      const { title, subtitle, systemImage, attributes } = action(
        id,
        trigger?.node ?? node,
        trigger?.part.props ?? {},
        {},
      )
      items.push({
        title,
        subtitle,
        systemImage,
        attributes,
        children: toItems(popup?.node.children ?? [], `${id}.`, handlers, window),
      })
    } else if (part.kind === 'separator') {
      sections.push([])
    }
  })
  const filled = sections.filter((section) => section.length > 0)
  if (filled.length < 2) return filled[0] ?? []
  return filled.map((section) => ({ title: '', inline: true, children: section }))
}
