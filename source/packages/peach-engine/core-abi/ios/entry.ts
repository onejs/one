import { setFrameEventDispatch } from '@one/runtime/core/ios/frame-event-registration'
import { createNativeCore } from '@one/runtime/core/ios/native-core'
import { NativeToggle } from '@one/runtime/ios/native-toggle'
import { Personality } from '@one/runtime/web/coreContract'
import { createBasicApp } from './basic-app'
import { NativeGPU } from './native-gpu'

const core = createNativeCore()
setFrameEventDispatch(
  createBasicApp(
    core,
    { ...globalThis.peachDevice, personality: Personality.ios },
    NativeToggle,
    NativeGPU,
  ),
)
