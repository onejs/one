import type { ContextMenuItem } from '../../../one-v3/src/ui/nativeMenuTypes'
export type { ContextMenuItem } from '../../../one-v3/src/ui/nativeMenuTypes'
import {
  isValidElement,
  useEffectEvent,
  useLayoutEffect,
  useRef,
  type ComponentProps,
  type ReactElement,
  type ReactNode,
  type Ref,
} from 'react'
import { NativeView } from '../native/view'
import { style } from '../web/client'
import { Box, observeHostChildren, type PeachInstance } from '../web/react-client'
import { containerListeners, sendNativeContainer } from './container-events'
import {
  ContainerKind,
  ContainerRecord,
  sameRecord,
  type MenuElement,
} from './container-record'
import {
  NativeContainerHost as NativeContainer,
  type ContainerEvent,
} from './native-container'
import type { AccessibilityProps } from '../web/coreContract'

type Props = {
  menu: ContextMenuItem
  disabled?: boolean
  onEvent(event: ContainerEvent): void
}

const contents = [style.ordinal('display', 'contents')]
const interactionKind = 'contextMenuInteraction'

// the UIMenu one context menu item describes; an action reports its id
function menuElement(item: ContextMenuItem): MenuElement {
  const shared = {
    title: item.title,
    subtitle: item.subtitle,
    image: item.systemImage
      ? { type: 'symbol' as const, name: item.systemImage }
      : undefined,
  }
  if (item.children)
    return {
      ...shared,
      displayInline: item.inline,
      children: item.children.map(menuElement),
    }
  const has = (name: string) => item.attributes?.includes(name) ?? false
  return {
    ...shared,
    identifier: item.id,
    state: item.state,
    disabled: has('disabled'),
    destructive: has('destructive'),
    hidden: has('hidden'),
    keepsMenuPresented: has('keepsMenuPresented'),
  }
}

// native/core/containers/context_menu_record.h reads these in this order
function contextMenuRecord(spec: {
  triggerNode?: number
  menu?: ContextMenuItem
  disabled?: boolean
  primaryAction?: boolean
  accessibility?: AccessibilityProps
}) {
  const out = new ContainerRecord(ContainerKind.contextMenu)
    .optionalNumber(spec.triggerNode)
    .flag(spec.disabled)
    .flag(spec.primaryAction)
    .string(spec.accessibility?.label)
    .string(spec.accessibility?.hint)
    .string(spec.accessibility?.value)
    .string(spec.accessibility?.identifier)
    .flag(!!spec.menu)
  if (spec.menu) out.menu(menuElement(spec.menu))
  return out
}

export function NativeContextMenu({
  menu,
  children,
  disabled,
  onEvent,
}: Props & {
  children: ReactElement
}) {
  const scope = useRef<PeachInstance>(null)
  const synchronize = useRef<() => void>(null)
  const emit = useEffectEvent(onEvent)
  const encode = useEffectEvent((triggerNode: number) =>
    contextMenuRecord({ triggerNode, menu, disabled }).bytes(),
  )
  useLayoutEffect(() => {
    const instance = scope.current!
    const owner = instance.node
    let mounted: { triggerNode: number; record: Uint8Array } | undefined
    const clear = () => {
      if (!mounted) return
      sendNativeContainer(
        owner,
        interactionKind,
        contextMenuRecord({ triggerNode: mounted.triggerNode }).bytes(),
      )
      mounted = undefined
    }
    const sync = () => {
      const child = instance.firstChild
      if (!child) {
        clear()
        return
      }
      if (instance.children.length !== 1 || child.nodeType === 3) {
        throw new Error(
          'Context menu requires one child element that renders a single view',
        )
      }
      const triggerNode = child.node
      const record = encode(triggerNode)
      if (mounted && sameRecord(mounted.record, record)) return
      if (mounted?.triggerNode !== triggerNode) clear()
      sendNativeContainer(owner, interactionKind, record)
      mounted = { triggerNode, record }
    }
    synchronize.current = sync
    const unsubscribe = observeHostChildren(instance, sync)
    containerListeners.set(owner, (event) => emit(event))
    return () => {
      synchronize.current = null
      unsubscribe()
      containerListeners.delete(owner)
      clear()
    }
  }, [])
  useLayoutEffect(() => synchronize.current?.(), [menu, disabled])
  if (!isValidElement(children)) {
    throw new Error('Context menu requires one child element')
  }
  return (
    <Box ref={scope} style={contents}>
      {children}
    </Box>
  )
}

export function NativeTapMenu({
  menu,
  children,
  style,
  disabled,
  accessibility,
  onEvent,
  ref,
}: Props & {
  children?: ReactNode
  style?: ComponentProps<typeof NativeContainer>['style']
  accessibility?: AccessibilityProps
  ref?: Ref<PeachInstance>
}) {
  const controller = useRef<{ send(record: ContainerRecord): void }>(null)
  useLayoutEffect(
    () =>
      controller.current!.send(
        contextMenuRecord({ menu, disabled, primaryAction: true, accessibility }),
      ),
    [menu, disabled, accessibility],
  )
  return (
    <NativeContainer
      ref={ref}
      kind="contextMenu"
      controller={controller}
      style={style}
      onEvent={onEvent}
    >
      {/* keep positioned descendants inside the view UIKit moves into the trigger */}
      <NativeView>{children}</NativeView>
    </NativeContainer>
  )
}
