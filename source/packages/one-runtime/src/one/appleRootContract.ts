import type { NativeViewHost } from '../native/nativeViewContract'
import type { ReactNode } from 'react'

export type PrepareAppleRoot = (startup: {
  headless?: boolean
  NativeView?: NativeViewHost
}) => Promise<ReactNode>

declare global {
  var peachTick: (time: number) => void
  var peachHeadless: boolean | undefined
  var peachAttachScene: (() => void) | undefined
  var peachStartTenantRoot: ((prepare: PrepareAppleRoot) => void) | undefined
}
