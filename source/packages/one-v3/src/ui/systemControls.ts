import type { ComponentType } from 'react'

export type SystemControls = {
  Switch?: ComponentType<{
    checked: boolean
    disabled: boolean
    label?: string
    press(): void
  }>
  Slider?: ComponentType<{
    value: number
    min: number
    max: number
    step: number
    disabled: boolean
    label?: string
    change(value: number): void
  }>
  Progress?: ComponentType<{ value: number | null; label?: string }>
  Toggle?: ComponentType<{
    pressed: boolean
    disabled: boolean
    text: string
    label?: string
    change(pressed: boolean): void
  }>
}

export const systemControls: SystemControls = {}
