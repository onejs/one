import type { ColorValue, StyleProp, ViewStyle } from '../../style/nativeStyleTypes'
import type { WebViewProps } from '../viewAttributes'
import type { ReactNode } from 'react'

export type CurvePreset = 'smooth' | 'smoother' | 'sharp' | 'gentle' | 'soft' | 'linear'

export interface CubicBezierCurve {
  type: 'cubicBezier'
  x1: number
  y1: number
  x2: number
  y2: number
}

export interface StopsCurve {
  type: 'stops'
  /** alpha values in [0,1], inner edge to outer edge. minimum 2 entries. */
  values: [number, number, ...number[]]
}

export type EdgeFadeCurve = CurvePreset | CubicBezierCurve | StopsCurve

export type EdgeFadeMode = 'mask' | 'overlay'

export interface EdgeConfig {
  /** fade depth in dp. overrides the component-level `size`. */
  size?: number
  /** gradient curve. overrides the component-level `curve`. */
  curve?: EdgeFadeCurve
  /** per-edge overlay color (overlay mode only). overrides `color`. */
  color?: ColorValue
}

export interface EdgeFadeProps extends WebViewProps {
  top?: boolean | number | EdgeConfig
  bottom?: boolean | number | EdgeConfig
  left?: boolean | number | EdgeConfig
  right?: boolean | number | EdgeConfig
  /** logical leading edge. maps to `left` in LTR, `right` in RTL. overrides the physical prop. */
  start?: boolean | number | EdgeConfig
  /** logical trailing edge. maps to `right` in LTR, `left` in RTL. overrides the physical prop. */
  end?: boolean | number | EdgeConfig
  /** default fade depth in dp for all enabled edges. */
  size?: number
  /** default gradient curve for all enabled edges. */
  curve?: EdgeFadeCurve
  /**
   * 'mask' paints no color: children alpha-fade to transparent. 'overlay'
   * paints a color gradient over the children. inferred from `color` when
   * omitted: color means overlay, otherwise mask.
   */
  mode?: EdgeFadeMode
  /**
   * overlay mode: gradient target color, opaque at the outer edge fading to
   * transparent at the inner edge. per-edge `EdgeConfig.color` overrides it.
   * ignored in mask mode. on iOS and Android a platform color, whose channels
   * cannot be read, paints black.
   */
  color?: ColorValue
  /**
   * corner radius in dp, clipping the children and the fade together. use
   * this instead of `style.borderRadius`,
   * which is ignored with a dev warning.
   */
  radius?: number
  style?: StyleProp<ViewStyle>
}

export type BlurTint =
  | 'light'
  | 'dark'
  | 'default'
  | 'extraLight'
  | 'regular'
  | 'prominent'
  | 'systemUltraThinMaterial'
  | 'systemThinMaterial'
  | 'systemMaterial'
  | 'systemThickMaterial'
  | 'systemChromeMaterial'
  | 'systemUltraThinMaterialLight'
  | 'systemThinMaterialLight'
  | 'systemMaterialLight'
  | 'systemThickMaterialLight'
  | 'systemChromeMaterialLight'
  | 'systemUltraThinMaterialDark'
  | 'systemThinMaterialDark'
  | 'systemMaterialDark'
  | 'systemThickMaterialDark'
  | 'systemChromeMaterialDark'

export interface BlurProps extends WebViewProps {
  /** blur strength, expo units 0-100. default 50. */
  intensity?: number
  /** material tint. default 'default'. */
  tint?: BlurTint
  style?: StyleProp<ViewStyle>
}

export interface MaskProps extends WebViewProps {
  /**
   * the mask subtree: opaque pixels show the content, transparent pixels
   * hide it. rendered offscreen (never displayed) and must fill the whole
   * view to mask it. anything but an element warns once and renders the
   * children unmasked.
   */
  maskElement?: ReactNode
  style?: StyleProp<ViewStyle>
}
