import type { ColorValue, StyleProp, ViewStyle } from "../../style/nativeStyleTypes.js";
import type { WebViewProps } from "../viewAttributes.js";
import type { ReactNode } from 'react';
export type CurvePreset = 'smooth' | 'smoother' | 'sharp' | 'gentle' | 'soft' | 'linear';
export interface CubicBezierCurve {
    type: 'cubicBezier';
    x1: number;
    y1: number;
    x2: number;
    y2: number;
}
export interface StopsCurve {
    type: 'stops';
    values: [number, number, ...number[]];
}
export type EdgeFadeCurve = CurvePreset | CubicBezierCurve | StopsCurve;
export type EdgeFadeMode = 'mask' | 'overlay';
export interface EdgeConfig {
    size?: number;
    curve?: EdgeFadeCurve;
    color?: ColorValue;
}
export interface EdgeFadeProps extends WebViewProps {
    top?: boolean | number | EdgeConfig;
    bottom?: boolean | number | EdgeConfig;
    left?: boolean | number | EdgeConfig;
    right?: boolean | number | EdgeConfig;
    start?: boolean | number | EdgeConfig;
    end?: boolean | number | EdgeConfig;
    size?: number;
    curve?: EdgeFadeCurve;
    mode?: EdgeFadeMode;
    color?: ColorValue;
    radius?: number;
    style?: StyleProp<ViewStyle>;
}
export type BlurTint = 'light' | 'dark' | 'default' | 'extraLight' | 'regular' | 'prominent' | 'systemUltraThinMaterial' | 'systemThinMaterial' | 'systemMaterial' | 'systemThickMaterial' | 'systemChromeMaterial' | 'systemUltraThinMaterialLight' | 'systemThinMaterialLight' | 'systemMaterialLight' | 'systemThickMaterialLight' | 'systemChromeMaterialLight' | 'systemUltraThinMaterialDark' | 'systemThinMaterialDark' | 'systemMaterialDark' | 'systemThickMaterialDark' | 'systemChromeMaterialDark';
export interface BlurProps extends WebViewProps {
    intensity?: number;
    tint?: BlurTint;
    style?: StyleProp<ViewStyle>;
}
export interface MaskProps extends WebViewProps {
    maskElement?: ReactNode;
    style?: StyleProp<ViewStyle>;
}
