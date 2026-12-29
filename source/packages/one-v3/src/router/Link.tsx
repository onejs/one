import {
  cloneElement,
  isValidElement,
  use,
  useCallback,
  useEffect,
  type ComponentPropsWithRef,
  type MouseEvent,
} from 'react'
import {
  applySearchParams,
  displayHref,
  resolveHref,
  type NavigationOptions,
  type NavigationTarget,
  type SearchUpdate,
} from './navigation'
import { useAppRuntime, useIsFocused } from './routeContext'
import { SplitRouteContext } from './splitScope'
import { withBasePath } from './webBasePath'
import type { Href } from './routeTypes'

export type LinkProps<T extends string | object = string> = Omit<
  ComponentPropsWithRef<'a'>,
  'href'
> & {
  href: Href<T>
  asChild?: boolean
  replace?: boolean
  push?: boolean
  prefetch?: boolean | 'code'
  scroll?: boolean
  mask?: Href
  // id of the Zoom.Source this link opens from
  zoom?: string
  searchParams?: SearchUpdate
  disabled?: boolean
  'data-testid'?: string
}

function handlesClick(event: MouseEvent<HTMLAnchorElement>, target?: string) {
  return (
    !event.defaultPrevented &&
    event.button === 0 &&
    !event.metaKey &&
    !event.ctrlKey &&
    !event.altKey &&
    !event.shiftKey &&
    (!target || target === '_self' || target === 'self') &&
    !event.currentTarget.hasAttribute('download')
  )
}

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
  const split = use(SplitRouteContext)
  const onClick = useCallback(
    (event?: MouseEvent<HTMLAnchorElement>) => {
      if (
        event &&
        (!handlesClick(event, event.currentTarget.target) || !navigation.resolve(href))
      )
        return
      event?.preventDefault()
      const change = replace ? navigation.replace : navigation.push
      const options = mask ? { mask: { href: mask } } : undefined
      void change(href, split?.options?.(href, options) ?? options).catch(console.error)
    },
    [navigation, href, replace, mask, split],
  )
  return {
    href: withBasePath(displayHref(mask ?? href)),
    role: 'link' as const,
    onClick,
  }
}

function LinkComponent<T extends string | object>({
  href,
  asChild,
  replace,
  push,
  prefetch,
  scroll,
  mask,
  zoom,
  searchParams,
  disabled,
  children,
  onClick,
  onMouseEnter,
  target,
  className,
  style,
  ...props
}: LinkProps<T>) {
  const { navigation } = useAppRuntime()
  const split = use(SplitRouteContext)
  // expose the immutable string to the react compiler
  const path = String(applySearchParams(resolveHref(href), searchParams))
  const visibleHref = withBasePath(displayHref(mask ? resolveHref(mask) : path))
  const child =
    asChild && isValidElement<ComponentPropsWithRef<'a'>>(children) ? children : undefined
  const linkTarget = target ?? child?.props.target
  const handleClick = useCallback(
    (event: MouseEvent<HTMLAnchorElement>) => {
      if (disabled) {
        event.preventDefault()
        return
      }
      child?.props.onClick?.(event)
      onClick?.(event)
      if (!handlesClick(event, linkTarget) || !navigation.resolve(path)) return
      event.preventDefault()
      const options: NavigationOptions = {
        scroll,
        zoom,
        ...(mask && { mask: { href: mask } }),
      }
      const change = replace
        ? navigation.replace
        : push
          ? navigation.push
          : navigation.navigate
      void change(path, split?.options?.(path, options) ?? options).catch(console.error)
    },
    [
      child,
      disabled,
      linkTarget,
      mask,
      navigation,
      onClick,
      path,
      push,
      replace,
      scroll,
      split,
      zoom,
    ],
  )
  const definedProps: Record<string, unknown> = {}
  for (const [key, value] of Object.entries(props)) {
    if (value !== undefined) definedProps[key] = value
  }
  const childClassName = child?.props.className
  const mergedClassName =
    childClassName && className
      ? `${childClassName} ${className}`
      : childClassName || className
  const mergedStyle =
    child?.props.style && style
      ? { ...child.props.style, ...style }
      : (style ?? child?.props.style)
  // before hydration the browser sees only the mask in href. keep the route for both taps and prefetch.
  const marker = { 'data-one-link': mask ? withBasePath(path) : '' }
  const anchorProps: ComponentPropsWithRef<'a'> = {
    ...definedProps,
    ...(mergedClassName && { className: mergedClassName }),
    ...(mergedStyle !== undefined && { style: mergedStyle }),
    href: visibleHref,
    target: linkTarget,
    ...marker,
    ...(disabled && { 'aria-disabled': true }),
    ...((prefetch === false || prefetch === 'code') && {
      'data-one-prefetch': prefetch || '',
    }),
    onClick: handleClick,
    onMouseEnter:
      child?.props.onMouseEnter || onMouseEnter
        ? (event) => {
            child?.props.onMouseEnter?.(event)
            onMouseEnter?.(event)
          }
        : undefined,
  }
  if (asChild) {
    if (!child) throw new Error('One Link asChild expects one element')
    return cloneElement(child, anchorProps)
  }
  return <a {...anchorProps}>{children}</a>
}

export const Link = /* @__PURE__ */ Object.assign(LinkComponent, { resolveHref })

export function Redirect({ href }: { href: NavigationTarget }) {
  const { navigation } = useAppRuntime()
  const split = use(SplitRouteContext)
  const focused = useIsFocused()
  const target = resolveHref(href)
  useEffect(() => {
    if (focused)
      void navigation.replace(target, split?.options?.(target)).catch(console.error)
  }, [navigation, focused, target, split])
  return null
}
