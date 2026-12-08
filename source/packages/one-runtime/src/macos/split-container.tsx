import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import {
  NativeContainerHost as NativeContainer,
  type ContainerEvent,
} from '@one/runtime/ios/native-container'
import {
  writeMacToolbarItems,
  type MacToolbarItem,
} from '@one/runtime/macos/toolbar-record'
import { NativeView } from '@one/runtime/native/view'
import { useLayoutEffect, useRef, type ReactNode } from 'react'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '@one/runtime/web/react-client'

const pane = { position: 'absolute', zIndex: 1 } satisfies ViewProps['style']

export function MacSplitContainer({
  sidebar,
  sidebarHeader,
  sidebarHeaderNode,
  content,
  middle,
  sidebarCollapsed,
  middleCollapsed,
  sidebarWidth,
  minSidebarWidth,
  maxSidebarWidth,
  sidebarHeaderHeight,
  toolbarItems,
  onEvent,
}: {
  sidebar: ReactNode
  sidebarHeader?: ReactNode
  sidebarHeaderNode?: number
  content: ReactNode
  middle?: ReactNode
  sidebarCollapsed: boolean
  middleCollapsed?: boolean
  sidebarWidth: number
  minSidebarWidth: number
  maxSidebarWidth: number
  sidebarHeaderHeight?: number
  toolbarItems?: readonly MacToolbarItem[]
  onEvent(event: ContainerEvent): void
}) {
  const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
  const sidebarView = useRef<PeachInstance>(null)
  const sidebarHeaderView = useRef<PeachInstance>(null)
  const contentView = useRef<PeachInstance>(null)
  const middleView = useRef<PeachInstance>(null)
  useLayoutEffect(() => {
    const record = new ContainerRecord(ContainerKind.macSplit)
      .number(sidebarView.current!.node)
      .number(contentView.current!.node)
      .number(sidebarHeaderNode ?? sidebarHeaderView.current?.node ?? 0)
      .number(middleView.current?.node ?? 0)
      .flag(sidebarCollapsed)
      .flag(middleCollapsed)
      .number(sidebarWidth)
      .number(minSidebarWidth)
      .number(maxSidebarWidth)
      .number(sidebarHeaderHeight ?? 0)
      .flag(toolbarItems !== undefined)
    if (toolbarItems) writeMacToolbarItems(record, toolbarItems)
    controller.current!.send(record)
  })
  return (
    <NativeContainer
      kind="macSplit"
      controller={controller}
      onEvent={onEvent}
      style={{ flex: 1 }}
    >
      <NativeView ref={sidebarView} style={pane}>
        {sidebar}
      </NativeView>
      {sidebarHeaderNode === undefined && (
        <NativeView ref={sidebarHeaderView} style={pane}>
          {sidebarHeader}
        </NativeView>
      )}
      <NativeView ref={contentView} style={pane}>
        {content}
      </NativeView>
      {middle !== undefined && (
        <NativeView ref={middleView} style={pane}>
          {middle}
        </NativeView>
      )}
    </NativeContainer>
  )
}
