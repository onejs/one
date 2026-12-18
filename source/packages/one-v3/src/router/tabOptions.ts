import { createElement, type ComponentType, type ReactNode } from 'react'
import type { ColorValue } from '../style/nativeStyleTypes'
import type { BarImageSource } from './uikitStackTypes'

type ResolvedTabIcon =
  | {
      type: 'image'
      source: BarImageSource
      imageMode: 'original' | 'template'
      name?: never
      mode?: never
    }
  | {
      type: 'sfSymbol' | 'xcasset'
      name: string
      mode: 'default' | 'monochrome' | 'original'
      source?: never
      imageMode?: never
    }

export type TabIconProps = { color: ColorValue; size: number; focused: boolean }

// an image tabBarIcon names: an image source, or an SF Symbol or asset catalog name
export type TabIconDescriptor =
  | {
      type: 'image'
      source: BarImageSource | BarImageSource[]
      // false draws the image in its own colors
      tinted?: boolean
    }
  | {
      type: 'sfSymbol' | 'xcasset'
      name: string
      renderingMode?: 'monochrome' | 'multicolor' | 'hierarchical' | 'palette'
    }

export type TabBarIcon =
  | TabIconDescriptor
  | ComponentType<TabIconProps>
  | ((props: TabIconProps) => ReactNode | TabIconDescriptor)

const wrappedComponents = new Set([
  Symbol.for('react.memo'),
  Symbol.for('react.forward_ref'),
])

function isWrappedComponent(value: unknown): value is ComponentType<TabIconProps> {
  return (
    typeof value === 'object' &&
    value !== null &&
    '$$typeof' in value &&
    typeof value.$$typeof === 'symbol' &&
    wrappedComponents.has(value.$$typeof)
  )
}

// tabBarIcon as react navigation calls it: a function of the tab's state that returns an
// element or an image descriptor. a memo or forwardRef component renders as an element.
export function tabIconValue(value: unknown, props: TabIconProps): unknown {
  if (typeof value === 'function') return value(props)
  return isWrappedComponent(value) ? createElement(value, props) : value
}

// the image descriptor a tabIconValue names, if it is one
export function resolveTabIcon(icon: unknown): ResolvedTabIcon | undefined {
  if (!icon || typeof icon !== 'object' || !('type' in icon)) return
  if (icon.type === 'image' && 'source' in icon) {
    const candidate: unknown = Array.isArray(icon.source) ? icon.source[0] : icon.source
    const source =
      typeof candidate === 'number' || typeof candidate === 'string'
        ? candidate
        : candidate &&
            typeof candidate === 'object' &&
            'uri' in candidate &&
            typeof candidate.uri === 'string'
          ? {
              uri: candidate.uri,
              scale:
                'scale' in candidate && typeof candidate.scale === 'number'
                  ? candidate.scale
                  : undefined,
            }
          : undefined
    if (source !== undefined)
      return {
        type: 'image',
        source,
        imageMode: 'tinted' in icon && icon.tinted === false ? 'original' : 'template',
      }
  }
  if (
    (icon.type !== 'sfSymbol' && icon.type !== 'xcasset') ||
    !('name' in icon) ||
    typeof icon.name !== 'string'
  )
    return
  const mode = 'renderingMode' in icon ? icon.renderingMode : undefined
  return {
    type: icon.type,
    name: icon.name,
    mode:
      mode === 'multicolor'
        ? 'original'
        : mode === 'monochrome'
          ? 'monochrome'
          : 'default',
  }
}

export function tabBadge(value: unknown) {
  return typeof value === 'string' || typeof value === 'number' ? value : undefined
}
