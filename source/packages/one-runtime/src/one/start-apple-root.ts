import { attachCommandFocus } from '../../../one-v3/src/commands/runtime'
import { setFrameEventDispatch } from '../core/ios/frame-event-registration'
import { createNativeCore } from '../core/ios/native-core'
import { createMacNativeCore } from '../macos/native-core'
import { Personality } from '../web/coreContract'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot } from '../web/react-client'
import { withNativeStylesheets } from './native-stylesheets'
import type { PrepareAppleRoot } from './appleRootContract'

export function startAppleRoot(platform: 'ios' | 'macos', prepare: PrepareAppleRoot) {
  if (globalThis.peachStartTenantRoot)
    return void globalThis.peachStartTenantRoot(prepare)
  if (globalThis.peachHeadless)
    return void (globalThis.peachAttachScene = () => {
      globalThis.peachHeadless = false
      globalThis.peachAttachScene = undefined
      startAppleRoot(platform, prepare)
    })
  const ios = platform === 'ios'
  const device = ios
    ? { ...globalThis.peachDevice, personality: Personality.ios }
    : globalThis.peachDevice
  const core =
    process.env.ONE_PLATFORM !== 'ios' && !ios
      ? createMacNativeCore()
      : createNativeCore()
  installDOMGlobals(core)
  const surface = core.createSurface(device)
  const root = createRoot(core, surface)
  if (globalThis.peachReadCommands) attachCommandFocus('main', root)
  setFrameEventDispatch(root)
  void prepare({})
    .then((app) => root.render(withNativeStylesheets(app)))
    .catch((error) => console.error('One startup failed', error))
}
