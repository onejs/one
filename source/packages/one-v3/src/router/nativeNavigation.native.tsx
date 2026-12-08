import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { useHeaderHeight as readHeaderHeight } from '@one/runtime/ios/stack-header-contexts'
import { Text } from '@one/runtime/react-native/Text'
import { cloneElement, isValidElement, useCallback } from 'react'
import { nativeViewProps, type WebViewProps } from '../platform/viewAttributes'
import { useRouter } from './hooks'
import {
  applySearchParams,
  displayHref,
  resolveHref,
  type SearchUpdate,
} from './navigation'
import { useAppRuntime } from './routeContext'
import type { StyleProp, TextStyle, ViewProps } from '../style/nativeStyleTypes'
import type { Href } from './routeTypes'

export const useHeaderHeight: () => number | undefined = readHeaderHeight

export { redirect } from './routeContext'

export function useLinkTo({
  href,
  replace,
  mask,
}: {
  href: string
  replace?: boolean
  mask?: string
}) {
  const { navigation } = useAppRuntime()
  const onClick = useCallback(
    (event?: GestureResponderEvent) => {
      if (event?.defaultPrevented) return
      const change = replace ? navigation.replace : navigation.push
      void change(href, mask ? { mask: { href: mask } } : undefined).catch(console.error)
    },
    [navigation, href, replace, mask],
  )
  return { href: displayHref(mask ?? href), role: 'link' as const, onClick }
}

type GestureResponderEvent = {
  defaultPrevented?: boolean
  preventDefault(): void
  stopPropagation(): void
  nativeEvent: {
    pageX: number
    pageY: number
    locationX: number
    locationY: number
    timestamp: number
    identifier: number
  }
}

type LinkPress = Omit<WebViewProps<ViewProps>, 'style'> & {
  style?: StyleProp<TextStyle>
  disabled?: boolean
  onClick?(event: GestureResponderEvent): void
  onLongPress?(event: GestureResponderEvent): void
}
export type LinkProps<T extends string | object = string> = Omit<LinkPress, 'href'> & {
  href: Href<T>
  replace?: boolean
  push?: boolean
  asChild?: boolean
  searchParams?: SearchUpdate
}

function NativeLink<T extends string | object>({
  href,
  replace,
  push,
  asChild,
  searchParams,
  children,
  onClick,
  ...props
}: LinkProps<T>) {
  const navigation = useRouter()
  const target = applySearchParams(resolveHref(href), searchParams)
  const change = replace
    ? navigation.replace
    : push
      ? navigation.push
      : navigation.navigate
  const child =
    asChild && isValidElement<{ onPress?: LinkPress['onClick'] }>(children)
      ? children
      : undefined
  const lineClamp = flattenStyleObject<TextStyle>(props.style)?.lineClamp
  const nativeProps = {
    ...nativeViewProps(props),
    numberOfLines: typeof lineClamp === 'number' ? lineClamp : undefined,
  }
  const press: LinkPress['onClick'] = (event) => {
    child?.props.onPress?.(event)
    onClick?.(event)
    if (!event?.defaultPrevented) void change(target).catch(console.error)
  }
  if (asChild) {
    if (!child) throw new Error('One Link asChild expects one element')
    const definedProps: Record<string, unknown> = {}
    for (const [key, value] of Object.entries(nativeProps)) {
      if (value !== undefined) definedProps[key] = value
    }
    return cloneElement(child, { ...definedProps, onPress: press })
  }
  return (
    <Text
      {...nativeProps}
      accessibilityRole={nativeProps.accessibilityRole ?? 'link'}
      onPress={press}
    >
      {children}
    </Text>
  )
}

export const Link = Object.assign(NativeLink, { resolveHref })

export { getURL } from './nativeContext'
export * from './index'
