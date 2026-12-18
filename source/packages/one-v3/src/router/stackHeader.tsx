import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import { Children, isValidElement, type ReactNode } from 'react'
import { useNavigation } from './hooks'
import type { ColorValue, StyleProp, TextStyle } from '../style/nativeStyleTypes'
import type { ScreenEntry, ScreenOptions } from './Stack'
import type { BarImageSource } from './uikitStackTypes'
import type { HeaderSearchOptions, UIKitStackOptions } from './uikitStackTypes'

type HeaderStyle = {
  backgroundColor?: ColorValue
  shadowColor?: 'transparent'
  color?: ColorValue
}

type TitleStyle = Pick<TextStyle, 'color' | 'fontFamily' | 'fontSize' | 'fontWeight'>

type AlignedTitleStyle = TitleStyle & { textAlign?: 'left' | 'center' }

type HeaderTitleProps = {
  children?: string
  large?: boolean
  style?: StyleProp<AlignedTitleStyle>
  largeStyle?: StyleProp<TitleStyle>
}

export type StackHeaderProps = {
  children?: ReactNode
  hidden?: boolean
  blurEffect?: UIKitStackOptions['headerBlurEffect']
  style?: StyleProp<HeaderStyle>
  largeStyle?: StyleProp<Omit<HeaderStyle, 'color'>>
}

type HeaderSideProps = { children?: ReactNode; asChild?: boolean }
type BackButtonProps = {
  children?: string
  displayMode?: 'default' | 'generic' | 'minimal'
  hidden?: boolean
  src?: BarImageSource
  style?: UIKitStackOptions['headerBackTitleStyle']
  withMenu?: boolean
}

function Left(_props: HeaderSideProps) {
  return null
}
function Right(_props: HeaderSideProps) {
  return null
}
function BackButton(_props: BackButtonProps) {
  return null
}

function Title(_props: HeaderTitleProps) {
  return null
}

function Header(_props: StackHeaderProps) {
  return null
}

export function StackSearchBar(_props: HeaderSearchOptions) {
  return null
}

export const StackHeader = /* @__PURE__ */ Object.assign(Header, {
  Title,
  Left,
  Right,
  BackButton,
  SearchBar: StackSearchBar,
})

export function stackHeaderOptions(options: ScreenOptions, header: StackHeaderProps) {
  const { children, hidden, blurEffect } = header
  if (hidden) return { ...options, headerShown: false }

  const style = flattenStyleObject<HeaderStyle>(header.style)
  const edge = flattenStyleObject<Omit<HeaderStyle, 'color'>>(header.largeStyle)
  const resolved: ScreenOptions = { ...options, headerShown: true }
  if (blurEffect !== undefined) resolved.headerBlurEffect = blurEffect
  if (style && 'backgroundColor' in style && style.backgroundColor !== undefined) {
    resolved.headerStyle = { backgroundColor: style.backgroundColor }
    if (style.backgroundColor === 'transparent') resolved.headerTransparent = true
  }
  if (style && 'shadowColor' in style)
    resolved.headerShadowVisible = style.shadowColor !== 'transparent'
  if (edge && 'backgroundColor' in edge && edge.backgroundColor !== undefined)
    resolved.headerLargeStyle = { backgroundColor: edge.backgroundColor }
  if (edge && 'shadowColor' in edge)
    resolved.headerLargeTitleShadowVisible = edge.shadowColor !== 'transparent'

  Children.forEach(children, (child) => {
    if (isValidElement<HeaderSearchOptions>(child) && child.type === StackSearchBar) {
      resolved.headerSearchBarOptions = child.props
      return
    }
    if (
      isValidElement<HeaderSideProps>(child) &&
      (child.type === Left || child.type === Right)
    ) {
      if (child.props.asChild)
        resolved[child.type === Left ? 'headerLeft' : 'headerRight'] = () =>
          child.props.children
      return
    }
    if (isValidElement<BackButtonProps>(child) && child.type === BackButton) {
      const { children, style, src, withMenu, displayMode, hidden } = child.props
      resolved.headerBackTitle = children
      resolved.headerBackTitleStyle = style
      resolved.headerBackIcon = src ? { type: 'image', source: src } : undefined
      resolved.headerBackButtonMenuEnabled = withMenu
      resolved.headerBackButtonDisplayMode = displayMode
      resolved.headerBackVisible = hidden === undefined ? undefined : !hidden
      return
    }
    if (!isValidElement<HeaderTitleProps>(child) || child.type !== Title) return
    const title = flattenStyleObject<AlignedTitleStyle>(child.props.style)
    const largeTitle = flattenStyleObject<TitleStyle>(child.props.largeStyle)
    if (child.props.children !== undefined) resolved.title = child.props.children
    if (child.props.large !== undefined)
      resolved.headerLargeTitleEnabled = child.props.large
    if (child.props.large) resolved.headerTransparent = true
    if (title) {
      const { textAlign, ...attributes } =
        'textAlign' in title ? title : { ...title, textAlign: undefined }
      if (textAlign !== undefined) resolved.headerTitleAlign = textAlign
      if (Object.keys(attributes).length) resolved.headerTitleStyle = attributes
    }
    if (largeTitle) resolved.headerLargeTitleStyle = largeTitle
  })
  return resolved
}

export type {
  BackButtonProps as StackHeaderBackButtonProps,
  HeaderSideProps as StackHeaderLeftProps,
  HeaderSideProps as StackHeaderRightProps,
  HeaderSearchOptions as StackHeaderSearchBarProps,
  HeaderTitleProps as StackHeaderTitleProps,
}

export function StackRouteHeader({
  render,
  screen,
  previous,
}: {
  render: NonNullable<ScreenOptions['header']>
  screen: ScreenEntry
  previous?: ScreenEntry
}) {
  const navigation = useNavigation()
  return render({
    options: screen.options,
    route: screen,
    navigation,
    back: previous && {
      title:
        typeof previous.options.headerTitle === 'string'
          ? previous.options.headerTitle
          : (previous.options.title ?? previous.name),
      href: previous.href,
    },
  })
}
