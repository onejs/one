import {
  Children,
  cloneElement,
  createElement,
  Fragment,
  isValidElement,
  use,
  useCallback,
  type ReactElement,
  type ReactNode,
  type Ref,
  type RefCallback,
  type SyntheticEvent,
} from 'react'
import { stripPosition, stripValueOf } from '../skin/compile'
import { SkinContext, SkinLayerShader, SkinMotionContext } from '../skin/context'
import { useSkinCues } from '../skin/useSkinCues'
import { resolveStyle, styleTags, type StyleInput } from '../style'
import type { PartElementProps } from '../jsx'
import type { Skin, SkinLayer, SkinRole } from '../skin/types'

// the conventions every One UI part follows: a part renders one element with no
// styles of its own, a `render` prop swaps that element, `style` and `className`
// may be functions of the part's state, the state also lands as data attributes,
// and props merge by one rule (caller handlers run first and may cancel ours).

export type PartStyle<State> = StyleInput | ((state: State) => StyleInput)
type PartClassName<State> = string | ((state: State) => string | undefined)
export type ElementProps = PartElementProps
// a part's own props, whose style may hold style() pieces until the part resolves it
type OwnProps = Omit<ElementProps, 'style'> & { style?: StyleInput }
export const controlAttributes = { 'data-one-ui-control': '' }
type PartRender<State> =
  | ReactElement<ElementProps>
  | ((props: ElementProps, state: State) => ReactElement)

interface Preventable {
  // skips what the part itself does for this event
  preventOneHandler(): void
}
export type PreventableEvent = SyntheticEvent & Preventable
// a handler written on the part reads the method; one forwarded from another element's props
// fits the second shape, whose unlike overloads keep it from typing `event`
type PartHandler<Handler> = Handler extends (event: infer Event) => void
  ?
      | { bivarianceHack(event: Event & Preventable): void }['bivarianceHack']
      | {
          bivarianceHack<_>(event: Event): void
          bivarianceHack(event: Event): void
        }['bivarianceHack']
  : Handler
type PartEvents<Props> = {
  [Name in keyof Props]: Name extends `on${string}`
    ? PartHandler<Props[Name]>
    : Props[Name]
}

export type PartProps<State> = PartEvents<
  Omit<PartElementProps, 'style' | 'className'>
> & {
  style?: PartStyle<State>
  className?: PartClassName<State>
  render?: PartRender<State>
  // the role the active skin draws this part with (`one/skin`)
  skin?: string
}

type Handler = (event: SyntheticEvent) => void

const handlerPrevented = new WeakSet<SyntheticEvent>()

function isHandlerKey(key: string) {
  return (
    key.length > 2 && key[0] === 'o' && key[1] === 'n' && key[2] >= 'A' && key[2] <= 'Z'
  )
}

function isHandler(value: unknown): value is Handler {
  return typeof value === 'function'
}

function preventable(event: SyntheticEvent): PreventableEvent {
  return Object.assign(event, { preventOneHandler: () => handlerPrevented.add(event) })
}

// one callback ref for two, stable while both are; a ref merged during render
// is read by no one until react attaches it
export function useMergedRefs<T>(
  a: Ref<T> | undefined,
  b: Ref<T> | undefined,
): RefCallback<T> {
  return useCallback((value: T | null) => mergeRefs(a, b)(value), [a, b])
}

export function mergeRefs<T>(...refs: (Ref<T> | undefined)[]): RefCallback<T> {
  return (value) => {
    const cleanups = refs.map((ref) => {
      if (typeof ref === 'function') return ref(value)
      if (ref) ref.current = value
      return undefined
    })
    return () => {
      cleanups.forEach((cleanup, index) => {
        const ref = refs[index]
        if (typeof cleanup === 'function') cleanup()
        else if (typeof ref === 'function') ref(null)
        else if (ref) ref.current = null
      })
    }
  }
}

const mergedPairs = new WeakMap<object, WeakMap<object, RefCallback<never>>>()

// the same callback while both refs are, so a render never detaches and reattaches them
function mergeRefPair<T>(
  a: Ref<T> | undefined,
  b: Ref<T> | undefined,
): Ref<T> | undefined {
  if (!a) return b
  if (!b) return a
  let pairs = mergedPairs.get(a)
  if (!pairs) mergedPairs.set(a, (pairs = new WeakMap()))
  let merged: RefCallback<T> | undefined = pairs.get(b)
  if (!merged) pairs.set(b, (merged = mergeRefs(a, b)))
  return merged
}

// one element can trigger two popups (a menu trigger with a tooltip), so it keeps both
// popups' anchor names instead of the caller's alone
function anchorNameOf(style: unknown): string | undefined {
  if (!style || typeof style !== 'object' || Array.isArray(style)) return undefined
  const name: unknown = Reflect.get(style, 'anchorName')
  return typeof name === 'string' ? name : undefined
}

// `ours` are the part's own props, `theirs` the caller's. theirs win for plain
// values and styles merge forward (`resolveStyle`); both handlers run, theirs first, and
// `event.preventOneHandler()` skips ours.
export function mergeProps(ours: OwnProps, theirs: OwnProps | undefined): OwnProps {
  if (!theirs) return ours
  const merged: OwnProps = { ...ours }
  for (const key in theirs) {
    if (!Object.prototype.hasOwnProperty.call(theirs, key)) continue
    const value: unknown = Reflect.get(theirs, key)
    if (key === 'style') {
      if (value !== undefined) {
        const ourAnchor = anchorNameOf(ours.style)
        const theirAnchor = anchorNameOf(theirs.style)
        merged.style =
          ours.style === undefined
            ? theirs.style
            : ourAnchor && theirAnchor && ourAnchor !== theirAnchor
              ? [ours.style, theirs.style, { anchorName: `${theirAnchor}, ${ourAnchor}` }]
              : [ours.style, theirs.style]
      }
      continue
    }
    if (key === 'className') {
      if (theirs.className) {
        merged.className = ours.className
          ? `${theirs.className} ${ours.className}`
          : theirs.className
      }
      continue
    }
    if (key === 'ref') {
      merged.ref = mergeRefPair(ours.ref, theirs.ref)
      continue
    }
    const own: unknown = Reflect.get(merged, key)
    if (isHandlerKey(key) && isHandler(value) && isHandler(own)) {
      Reflect.set(merged, key, (event: SyntheticEvent) => {
        value(preventable(event))
        if (!handlerPrevented.has(event)) own(event)
      })
    } else if (value !== undefined) {
      Reflect.set(merged, key, value)
    }
  }
  return merged
}

const stateAttributeNames = new Map<string, `data-${string}`>()

// state reaches styles one way: functions of state for style and className, and
// on web the same state as data attributes. `true` becomes a bare attribute,
// `false` and undefined drop it, a string becomes its value.
export function stateAttributes(
  attributes: Record<string, string | boolean | undefined>,
) {
  const out: Record<`data-${string}`, string> = {}
  for (const key in attributes) {
    if (!Object.prototype.hasOwnProperty.call(attributes, key)) continue
    const value = attributes[key]
    if (value !== true && typeof value !== 'string') continue
    let name = stateAttributeNames.get(key)
    if (name === undefined) {
      name =
        `data-${key.replace(/[A-Z]/g, (letter) => `-${letter.toLowerCase()}`)}` as const
      if (stateAttributeNames.size < 256) stateAttributeNames.set(key, name)
    }
    out[name] = value === true ? '' : value
  }
  return out
}

// a part is drawn by the role it names with `skin`, or else by the role that
// has its own name (`dialog.popup`, `menu.item`) when the active skin has one,
// so a part used bare picks up the theme around it
export function renderPart<State>(
  tag: string,
  state: State,
  own: OwnProps,
  props: PartProps<State>,
  name?: string,
): ReactElement {
  const roleName = props.skin ?? name
  return roleName
    ? createElement(SkinPart<State>, { tag, state, own, props, roleName })
    : buildPart(tag, state, own, props)
}

// a skinned part reads the active skin, which draws it by its role's name
function SkinPart<State>({
  tag,
  state,
  own,
  props,
  roleName,
}: PartInput<State> & { roleName: string }) {
  const skin = use(SkinContext)
  const Motion = use(SkinMotionContext)
  const role = skin?.roles.get(roleName)
  useSkinCues(role?.cues, role?.cues ? state : null)
  const scale = skin?.scale ?? 1
  if (Motion && role?.strip && role.motion?.kind === 'spring') {
    return createElement(Motion, {
      role: roleName,
      target: stripValueOf(role, state) ?? 0,
      children: (stripValue: number) =>
        buildPart(tag, state, own, props, { role, scale, stripValue }),
    })
  }
  return buildPart(tag, state, own, props, role && { role, scale })
}

type PartInput<State> = {
  tag: string
  state: State
  own: OwnProps
  props: PartProps<State>
}

function buildPart<State>(
  tag: string,
  state: State,
  own: OwnProps,
  { render, style, className, skin: _skin, ...caller }: PartProps<State>,
  skinned?: { role: SkinRole; scale: number; stripValue?: number },
): ReactElement {
  for (const key of Object.keys(caller)) {
    const handler: unknown = Reflect.get(caller, key)
    // merging gives the event its method only where the part handles it too
    if (isHandlerKey(key) && isHandler(handler) && !isHandler(Reflect.get(own, key)))
      Reflect.set(caller, key, (event: SyntheticEvent) => handler(preventable(event)))
  }
  const resolvedCallerStyle = typeof style === 'function' ? style(state) : style
  const resolvedCallerClassName =
    typeof className === 'function' ? className(state) : className
  let props = mergeProps(own, {
    ...caller,
    ...(resolvedCallerStyle !== undefined ? { style: resolvedCallerStyle } : undefined),
    ...(resolvedCallerClassName !== undefined
      ? { className: resolvedCallerClassName }
      : undefined),
  })
  if (isValidElement(render)) props = mergeProps(props, render.props)
  if (
    tag === 'button' &&
    render &&
    props.role !== 'link' &&
    !(isValidElement(render) && render.type === 'a')
  ) {
    props = { ...controlAttributes, ...props }
  }
  const resolved = resolveStyle(props.style)
  const combinedClassName = props.className
    ? resolved.className
      ? `${props.className} ${resolved.className}`
      : props.className
    : resolved.className
  const element: ElementProps = {
    ...props,
    style: resolved.style,
    className: combinedClassName || undefined,
  }
  if (skinned)
    skinElement(element, skinned.role, state, skinned.scale, skinned.stripValue)
  const rendered =
    typeof render === 'function'
      ? render(element, state)
      : isValidElement(render)
        ? cloneElement(render, element)
        : createElement(tag, element)
  // the server hoists the rules this element uses; the client renders the same
  // shape with nothing in that slot so ids and hydration line up
  return resolved.atoms?.length
    ? createElement(Fragment, null, rendered, styleTags(resolved.atoms))
    : rendered
}

// the skin's class goes after the app's so its rules apply alongside them, a
// strip's frame is inline because it follows a value, and layers wrap the
// children: underlays first, overlays last
function skinElement(
  element: ElementProps,
  role: SkinRole,
  state: unknown,
  scale: number,
  stripValue?: number,
) {
  element.className = [element.className, role.className].filter(Boolean).join(' ')
  const position = stripPosition(role, state, scale, stripValue)
  if (position) element.style = { ...element.style, backgroundPosition: position }
  if (!role.underlays.length && !role.overlays.length) return
  const layer = ({ className, shader }: SkinLayer) =>
    createElement(
      'span',
      { key: className, className, 'aria-hidden': true },
      shader && createElement(SkinLayerShader, { shader, state }),
    )
  element.children = createElement(
    Fragment,
    null,
    ...role.underlays.map(layer),
    element.children,
    ...role.overlays.map(layer),
  )
}

export function RenderPart<State>({
  tag,
  state,
  own,
  props,
  name,
}: PartInput<State> & { name?: string }) {
  return renderPart(tag, state, own, props, name)
}

// true when the active skin claims a control's own role or any part inside it
export function hasSkinRole(node: ReactNode, skin: Skin | null, own?: string): boolean {
  if (
    !skin ||
    (skin.controls ?? (skin.layer === 'theme' ? 'native' : 'drawn')) === 'native'
  )
    return false
  if (own !== undefined && skin.roles.has(own)) return true
  if (Array.isArray(node)) return node.some((child) => hasSkinRole(child, skin))
  if (!isValidElement<{ skin?: string; children?: ReactNode }>(node)) return false
  if (typeof node.props.skin === 'string' && skin.roles.has(node.props.skin)) return true
  return hasSkinRole(node.props.children, skin)
}

// a name or an index on a part leaves the system's drawing in place
export function hasCustomParts(
  node: ReactNode,
  parts: readonly ReactElement['type'][],
): boolean {
  return Children.toArray(node).some(
    (child) =>
      !isValidElement<{ children?: ReactNode }>(child) ||
      !parts.includes(child.type) ||
      Object.keys(child.props).some(
        (name) => !/^(?:children|index|aria-.*|data-.*)$/.test(name),
      ) ||
      hasCustomParts(child.props.children, parts),
  )
}

// all the text in a tree of elements, as the system reads a label
export function textOf(node: ReactNode): string {
  if (typeof node === 'string' || typeof node === 'number') return String(node)
  if (Array.isArray(node)) return node.map(textOf).join('')
  if (isValidElement<{ children?: ReactNode }>(node)) return textOf(node.props.children)
  return ''
}
