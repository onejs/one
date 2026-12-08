import { ContainerKind, ContainerRecord } from '@one/runtime/ios/container-record'
import { NativeContainer } from '@one/runtime/ios/native-container'
import { useLayoutEffect, useRef, type ComponentProps } from 'react'
import { NativeList } from './tabsNative'
import type { TabsListProps } from './tabsTypes'

export { Root, Panel, Tab, Indicator } from './tabsNative'
export type * from './tabsTypes'

type RenderSegments = ComponentProps<typeof NativeList>['renderSegments']

function Segments({
  tabs,
  value,
  label,
  select,
}: {
  tabs: Parameters<RenderSegments>[0]
  value: string | undefined
  label: string | undefined
  select: (value: string) => void
}) {
  const controller = useRef<{ send(spec: object): void }>(null)
  useLayoutEffect(() => {
    const record = new ContainerRecord(ContainerKind.androidTabs)
      .flag(true)
      .string(value)
      .count(tabs.length)
    for (const tab of tabs) record.string(tab.title).string(tab.value).flag(tab.disabled)
    controller.current?.send(record)
  })
  return (
    <NativeContainer
      kind="androidTabs"
      controller={controller}
      accessibilityLabel={label}
      style={{ width: '100%', height: 48 }}
      onEvent={({ event, payload }) => {
        if (event === 'selected' && typeof payload.value === 'string')
          select(payload.value)
      }}
    />
  )
}

export function List(props: TabsListProps) {
  return (
    <NativeList
      {...props}
      renderSegments={(tabs, value, label, select) => (
        <Segments tabs={tabs} value={value} label={label} select={select} />
      )}
    />
  )
}
