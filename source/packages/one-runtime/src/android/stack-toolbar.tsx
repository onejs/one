import { useLayoutEffect, useRef, type ComponentProps } from 'react'
import { useWindowSize } from '../../../one-v3/src/platform/windowSize'
import { dispatchHeaderSearch } from '../../../one-v3/src/router/uikitStackTypes'
import { ContainerKind, ContainerRecord } from '../ios/container-record'
import { NativeContainer } from '../ios/native-container'
import type { UIKitStack } from '../ios/uikit-stack'

export const androidToolbarHeight = 56

export function AndroidStackToolbar({
  options,
  name,
  onBack,
}: {
  options: ComponentProps<typeof UIKitStack>['descriptors'][string]['options']
  name: string
  onBack?: () => void
}) {
  useWindowSize()
  const controller = useRef<{ send(spec: object): void }>(null)
  const title =
    (typeof options.headerTitle === 'string' ? options.headerTitle : options.title) ??
    name
  const { safeArea } = __peachCall('deviceMetrics')
  const style = options.headerStyle
  const background =
    style && typeof style === 'object' && 'backgroundColor' in style
      ? style.backgroundColor
      : undefined
  const search = options.headerSearchBarOptions
  const placeholder = search?.placeholder
  const backLabel = options.headerBackTitle ?? 'Back'
  const actions =
    options
      .unstable_headerRightItems?.({ canGoBack: !!onBack, tintColor: 'currentColor' })
      .flatMap((item) => (item.type === 'button' && item.label ? [item] : [])) ?? []
  useLayoutEffect(() => {
    const record = new ContainerRecord(ContainerKind.androidToolbar)
      .string(title)
      .number(safeArea.top)
      .flag(!!onBack && options.headerBackVisible !== false)
      .string(backLabel)
      .string(search ? (placeholder ?? 'Search') : undefined)
      .count(actions.length)
    for (const action of actions)
      record.string(action.label).flag(action.disabled).string(action['aria-label'])
    controller.current?.send(record)
  })
  return (
    <NativeContainer
      kind="androidToolbar"
      controller={controller}
      style={{
        height: androidToolbarHeight + safeArea.top,
        flexShrink: 0,
        ...(options.headerTransparent
          ? { position: 'absolute', top: 0, left: 0, right: 0 }
          : null),
        backgroundColor: typeof background === 'string' ? background : undefined,
      }}
      onEvent={({ event, payload }) => {
        if (event === 'back') {
          onBack?.()
          return
        }
        if (event === 'action') {
          if (typeof payload.index === 'number') actions[payload.index]?.onClick()
          return
        }
        dispatchHeaderSearch(search, event, payload.text)
      }}
    />
  )
}
