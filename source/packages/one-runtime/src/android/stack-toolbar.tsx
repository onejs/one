import { useLayoutEffect, useRef } from 'react'
import { useWindowSize } from '../../../one-v3/src/platform/windowSize'
import { ContainerKind, ContainerRecord } from '../ios/container-record'
import { NativeContainer } from '../ios/native-container'
import type { UIKitStackOptions } from '../../../one-v3/src/router/uikitStackTypes'

export const androidToolbarHeight = 56

export function AndroidStackToolbar({
  options,
  name,
  onBack,
}: {
  options: Record<string, unknown> & Pick<UIKitStackOptions, 'unstable_headerRightItems'>
  name: string
  onBack?: () => void
}) {
  useWindowSize()
  const controller = useRef<{ send(spec: object): void }>(null)
  const title =
    typeof options.headerTitle === 'string' ? options.headerTitle : options.title
  const { safeArea } = __peachCall('deviceMetrics')
  const style = options.headerStyle
  const background =
    style && typeof style === 'object' && 'backgroundColor' in style
      ? style.backgroundColor
      : undefined
  const searchOptions = options.headerSearchBarOptions
  const search =
    searchOptions && typeof searchOptions === 'object' ? searchOptions : undefined
  const placeholder = search && 'placeholder' in search ? search.placeholder : undefined
  const backLabel =
    typeof options.headerBackTitle === 'string' ? options.headerBackTitle : 'Back'
  const actions =
    options
      .unstable_headerRightItems?.({ canGoBack: !!onBack, tintColor: 'currentColor' })
      .flatMap((item) => (item.type === 'button' && item.label ? [item] : [])) ?? []
  useLayoutEffect(() => {
    const record = new ContainerRecord(ContainerKind.androidToolbar)
      .string(typeof title === 'string' ? title : name)
      .number(safeArea.top)
      .flag(!!onBack && options.headerBackVisible !== false)
      .string(backLabel)
      .string(
        search ? (typeof placeholder === 'string' ? placeholder : 'Search') : undefined,
      )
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
        if (search) {
          const handler = Object.entries(search).find(([name]) => name === event)?.[1]
          if (typeof handler === 'function')
            handler({
              nativeEvent: { text: typeof payload.text === 'string' ? payload.text : '' },
            })
        }
      }}
    />
  )
}
