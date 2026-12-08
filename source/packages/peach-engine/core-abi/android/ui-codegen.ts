import { NativeBlur, NativeEdgeFade, NativeMask } from '../ios/native-effects'
import { NativeCamera } from '../ios/native-one-hosts'
import { NativePager } from '../native/pager'

export { default as codegenNativeCommands } from '@one/runtime/native/commands'

export function codegenNativeComponent(name: string) {
  if (name === 'OneNativeBlur') return NativeBlur
  if (name === 'OneNativeMask') return NativeMask
  if (name === 'OneNativeEdgeFade') return NativeEdgeFade
  if (name === 'OneNativePager') return NativePager
  if (name === 'OneNativeCamera') return NativeCamera
  throw new Error(`native component ${name} has no standalone Android host`)
}
