import { Children, Fragment, createElement, isValidElement, type ReactNode } from 'react'
import type { SFSymbolName } from '../generated/sfSymbolNames'

export type WidgetStyle = {
  color?: string
  backgroundColor?: string
  fontSize?: number
  fontWeight?: 'regular' | 'medium' | 'semibold' | 'bold'
  fontDesign?: 'default' | 'rounded' | 'serif' | 'monospaced'
  padding?: number
  borderRadius?: number
  spacing?: number
  width?: number
  height?: number
  opacity?: number
  lineLimit?: number
  alignment?: 'leading' | 'center' | 'trailing'
}

type WidgetProps = { children?: ReactNode; style?: WidgetStyle }
type ImageProps = Omit<WidgetProps, 'children'> & { systemName: SFSymbolName }
type ProgressProps = Omit<WidgetProps, 'children'> & { value: number; total?: number }
type ShapeProps = Omit<WidgetProps, 'children'> & { fill?: string; cornerRadius?: number }
type LinkProps = WidgetProps & { url: string }
type ButtonProps = WidgetProps & { action: string; value?: string }

// the raw tags, for programs that write them under react's jsx
declare module 'react' {
  namespace JSX {
    interface IntrinsicElements {
      'one-widget-text': WidgetProps
      'one-widget-vstack': WidgetProps
      'one-widget-hstack': WidgetProps
      'one-widget-zstack': WidgetProps
      'one-widget-spacer': Omit<WidgetProps, 'children'>
      'one-widget-divider': Omit<WidgetProps, 'children'>
      'one-widget-image': ImageProps
      'one-widget-progress': ProgressProps
      'one-widget-gauge': ProgressProps
      'one-widget-circle': ShapeProps
      'one-widget-rectangle': ShapeProps
      'one-widget-rounded-rectangle': ShapeProps
      'one-widget-link': LinkProps
      'one-widget-button': ButtonProps
    }
  }
}

// each view renders its tag, which node() below reads; nothing mounts it
function view<Props extends object>(tag: string) {
  return (props: Props) => createElement(tag, props)
}

const tags = {
  Text: 'one-widget-text',
  VStack: 'one-widget-vstack',
  HStack: 'one-widget-hstack',
  ZStack: 'one-widget-zstack',
  Spacer: 'one-widget-spacer',
  Divider: 'one-widget-divider',
  Image: 'one-widget-image',
  Progress: 'one-widget-progress',
  Gauge: 'one-widget-gauge',
  Circle: 'one-widget-circle',
  Rectangle: 'one-widget-rectangle',
  RoundedRectangle: 'one-widget-rounded-rectangle',
  Link: 'one-widget-link',
  Button: 'one-widget-button',
}

export const WidgetUI = Object.freeze({
  Text: view<WidgetProps>(tags.Text),
  VStack: view<WidgetProps>(tags.VStack),
  HStack: view<WidgetProps>(tags.HStack),
  ZStack: view<WidgetProps>(tags.ZStack),
  Spacer: view<Omit<WidgetProps, 'children'>>(tags.Spacer),
  Divider: view<Omit<WidgetProps, 'children'>>(tags.Divider),
  Image: view<ImageProps>(tags.Image),
  Progress: view<ProgressProps>(tags.Progress),
  Gauge: view<ProgressProps>(tags.Gauge),
  Circle: view<ShapeProps>(tags.Circle),
  Rectangle: view<ShapeProps>(tags.Rectangle),
  RoundedRectangle: view<ShapeProps>(tags.RoundedRectangle),
  Link: view<LinkProps>(tags.Link),
  Button: view<ButtonProps>(tags.Button),
})

const widgetTypes = new Set<string>(Object.values(tags))

export type ActivityView = {
  lockScreen: ReactNode
  compactLeading?: ReactNode
  compactTrailing?: ReactNode
  minimal?: ReactNode
  expandedLeading?: ReactNode
  expandedTrailing?: ReactNode
  expandedBottom?: ReactNode
}

type Node = {
  type: string
  text?: string
  style?: WidgetStyle
  children?: Node[]
  systemName?: string
  value?: number | string
  total?: number
  fill?: string
  cornerRadius?: number
  url?: string
  action?: string
}

const hexColor = /^#[0-9a-fA-F]{6}$/

const styleNumberKeys = [
  'fontSize',
  'padding',
  'borderRadius',
  'spacing',
  'width',
  'height',
  'opacity',
] as const

const styleStringKeys = ['fontWeight', 'fontDesign', 'alignment'] as const

// every style value must survive the generated Swift decoder, which reads
// numbers as Double, lineLimit as Int, and colors as #rrggbb. anything else
// fails the whole layout decode, so reject it here where the error is visible.
function checkStyle(style: WidgetStyle | undefined, fill?: unknown): void {
  if (fill != null && (typeof fill !== 'string' || !hexColor.test(fill))) {
    throw new Error('WidgetUI fill must be six-digit hex like #1685B1')
  }
  if (style == null) return
  if (typeof style !== 'object' || Array.isArray(style)) {
    throw new Error('WidgetUI style must be an object')
  }
  for (const key of ['color', 'backgroundColor'] as const) {
    const value = style[key]
    if (value != null && (typeof value !== 'string' || !hexColor.test(value))) {
      throw new Error(`WidgetUI ${key} must be six-digit hex like #1685B1`)
    }
  }
  if (
    style.lineLimit != null &&
    (typeof style.lineLimit !== 'number' || !Number.isInteger(style.lineLimit))
  ) {
    throw new Error('WidgetUI lineLimit must be an integer')
  }
  for (const key of styleNumberKeys) {
    if (style[key] != null && typeof style[key] !== 'number') {
      throw new Error(`WidgetUI ${key} must be a number`)
    }
  }
  for (const key of styleStringKeys) {
    if (style[key] != null && typeof style[key] !== 'string') {
      throw new Error(`WidgetUI ${key} must be a string`)
    }
  }
}

function node(view: ReactNode): Node | null {
  if (view == null || typeof view === 'boolean') return null
  if (typeof view === 'string' || typeof view === 'number') {
    return { type: 'text', text: String(view) }
  }
  if (Array.isArray(view)) {
    return { type: 'vstack', children: children(view) }
  }
  if (!isValidElement<WidgetProps & Record<string, unknown>>(view)) {
    throw new Error('Widget JSX needs a WidgetUI root')
  }
  if (view.type === Fragment) {
    return { type: 'vstack', children: children(view.props.children) }
  }
  if (typeof view.type === 'function') {
    if (view.type.prototype && 'isReactComponent' in view.type.prototype) {
      throw new Error('Widget JSX supports pure function components')
    }
    return node(Reflect.apply(view.type, undefined, [view.props]))
  }
  if (typeof view.type !== 'string' || !widgetTypes.has(view.type)) {
    throw new Error('Widget JSX only supports WidgetUI primitives and pure components')
  }
  const type = view.type.slice('one-widget-'.length)
  const {
    children: content,
    style,
    fill,
    cornerRadius,
    systemName,
    value,
    url,
    action,
  } = view.props
  checkStyle(style, fill)
  if (cornerRadius != null && typeof cornerRadius !== 'number') {
    throw new Error('WidgetUI cornerRadius must be a number')
  }
  if (type === 'text') {
    const parts = Children.toArray(content)
    if (parts.some((part) => typeof part !== 'string' && typeof part !== 'number')) {
      throw new Error('WidgetUI.Text children must be text or numbers')
    }
    return { type, text: parts.join(''), style }
  }
  if (type === 'image') {
    if (typeof systemName !== 'string' || !systemName) {
      throw new Error('WidgetUI.Image needs a systemName')
    }
    return { type, style, systemName }
  }
  if (type === 'progress' || type === 'gauge') {
    const total = view.props.total ?? 1
    if (
      typeof value !== 'number' ||
      !Number.isFinite(value) ||
      typeof total !== 'number' ||
      !Number.isFinite(total) ||
      total <= 0
    ) {
      throw new Error(
        'WidgetUI progress values must be finite and total must be positive',
      )
    }
    return { type, style, value, total }
  }
  if (type === 'circle' || type === 'rectangle' || type === 'rounded-rectangle') {
    return {
      type,
      style,
      fill: typeof fill === 'string' ? fill : undefined,
      cornerRadius: typeof cornerRadius === 'number' ? cornerRadius : undefined,
    }
  }
  if (type === 'link') {
    if (typeof url !== 'string' || !URL.canParse(url)) {
      throw new Error('WidgetUI.Link needs an absolute URL')
    }
    return { type, style, url, children: children(content) }
  }
  if (type === 'button') {
    if (typeof action !== 'string' || !action.trim()) {
      throw new Error('WidgetUI.Button needs a non-empty action string')
    }
    if (value !== undefined && typeof value !== 'string') {
      throw new Error('WidgetUI.Button value must be a string')
    }
    return {
      type,
      action,
      value,
      style,
      children: children(content),
    }
  }
  if (type === 'spacer' || type === 'divider') return { type, style }
  return { type, style, children: children(content) }
}

function children(content: ReactNode): Node[] {
  const nodes: Node[] = []
  for (const child of Children.toArray(content)) {
    const next = node(child)
    if (next) nodes.push(next)
  }
  return nodes
}

export function encodeWidgetView(view: ReactNode): string {
  const root = node(view)
  if (!root) {
    throw new Error('Widget JSX needs a WidgetUI root')
  }
  return JSON.stringify(root)
}

export type ActivityContentState = {
  status: string
  value: string
  layout: Record<keyof ActivityView, Node | null> & { lockScreen: Node }
}

function buildActivityLayout(view: ActivityView): ActivityContentState['layout'] {
  const lockScreen = node(view.lockScreen)
  if (!lockScreen) {
    throw new Error('Live Activity JSX needs a lockScreen layout')
  }
  const layout: ActivityContentState['layout'] = {
    lockScreen,
    compactLeading: view.compactLeading == null ? null : node(view.compactLeading),
    compactTrailing: view.compactTrailing == null ? null : node(view.compactTrailing),
    minimal: view.minimal == null ? null : node(view.minimal),
    expandedLeading: view.expandedLeading == null ? null : node(view.expandedLeading),
    expandedTrailing: view.expandedTrailing == null ? null : node(view.expandedTrailing),
    expandedBottom: view.expandedBottom == null ? null : node(view.expandedBottom),
  }
  const encoded = JSON.stringify(layout)
  if (new TextEncoder().encode(encoded).length > 3500) {
    throw new Error('Live Activity JSX must fit within 3500 UTF-8 bytes')
  }
  return layout
}

export function encodeActivityView(view: ActivityView): string {
  return JSON.stringify(buildActivityLayout(view))
}

export function activityContentState(view: ActivityView): ActivityContentState {
  return { status: '', value: '', layout: buildActivityLayout(view) }
}
