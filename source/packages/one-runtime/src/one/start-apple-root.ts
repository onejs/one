import { attachCommandFocus } from '../../../one-v3/src/commands/runtime'
import { setFrameEventDispatch } from '../core/ios/frame-event-registration'
import { createDesktopCore, createNativeCore } from '../core/ios/native-core'
import { Personality } from '../web/coreContract'
import { installDOMGlobals } from '../web/dom-window'
import { createRoot, onReactRenderError } from '../web/react-client'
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
      ? createDesktopCore('macos')
      : createNativeCore()
  installDOMGlobals(core)
  const surface = core.createSurface(device)
  const root = createRoot(core, surface)
  if (globalThis.peachReadCommands) attachCommandFocus('main', root)
  setFrameEventDispatch(root)
  // an update on trial that cannot show its first route goes back to the version before it
  if (ios)
    onReactRenderError((_, caught) => {
      if (!caught) __peachCall('startupFailed')
    })
  void prepare({})
    .then((app) => root.render(withNativeStylesheets(app)))
    .catch((error) => {
      console.error('One startup failed', error)
      if (ios) __peachCall('startupFailed')
    })
}
