import { codegenNativeComponent } from 'react-native'
import { codegenNativeCommands } from 'react-native'
import type * as React from 'react'
// owned uniform pager spec; independent of the SwiftUI catalog.
import type { HostComponent, ViewProps } from 'react-native'
import type { CodegenTypes } from 'react-native'

interface NativeProps extends ViewProps {
  initialPage?: CodegenTypes.WithDefault<CodegenTypes.Int32, 0>
  scrollEnabled?: CodegenTypes.WithDefault<boolean, true>
  orientation?: CodegenTypes.WithDefault<'horizontal' | 'vertical', 'horizontal'>
  layoutDirection?: CodegenTypes.WithDefault<'ltr' | 'rtl', 'ltr'>
  offscreenPageLimit?: CodegenTypes.WithDefault<CodegenTypes.Int32, -1>
  pageMargin?: CodegenTypes.WithDefault<CodegenTypes.Double, 0>
  overdrag?: CodegenTypes.WithDefault<boolean, false>
  overScrollMode?: CodegenTypes.WithDefault<'auto' | 'always' | 'never', 'auto'>
  keyboardDismissMode?: CodegenTypes.WithDefault<'none' | 'on-drag', 'none'>
  edgeSwipeWidth?: CodegenTypes.WithDefault<CodegenTypes.Double, 0>
  onPageScroll?: CodegenTypes.DirectEventHandler<
    Readonly<{ position: CodegenTypes.Int32; offset: CodegenTypes.Double }>
  >
  onPageSelected?: CodegenTypes.DirectEventHandler<
    Readonly<{ position: CodegenTypes.Int32 }>
  >
  onPageScrollStateChanged?: CodegenTypes.DirectEventHandler<
    Readonly<{ pageScrollState: string }>
  >
}
interface NativeCommands {
  setPage(
    viewRef: React.ElementRef<HostComponent<NativeProps>>,
    index: CodegenTypes.Int32,
  ): void
  setPageWithoutAnimation(
    viewRef: React.ElementRef<HostComponent<NativeProps>>,
    index: CodegenTypes.Int32,
  ): void
  setScrollEnabledImperatively(
    viewRef: React.ElementRef<HostComponent<NativeProps>>,
    enabled: boolean,
  ): void
}
export const Commands = codegenNativeCommands<NativeCommands>({
  supportedCommands: [
    'setPage',
    'setPageWithoutAnimation',
    'setScrollEnabledImperatively',
  ],
})
export default codegenNativeComponent<NativeProps>('OneNativePager')
