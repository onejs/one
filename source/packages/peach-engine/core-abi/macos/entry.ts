import { setFrameEventDispatch } from '@one/runtime/core/ios/frame-event-registration'
import { createDesktopCore } from '@one/runtime/core/ios/native-core'
import { NativeToggle } from '@one/runtime/ios/native-toggle'
import { installDOMGlobals } from '@one/runtime/web/dom-window'
import { createElement } from 'react'
import { ShaderEffect } from '../../../one-v3/src/platform/Shader.native'
import { createBasicApp } from '../ios/basic-app'

function Backdrop() {
  return createElement(ShaderEffect, {
    source: `
fn shade(uv: vec2f) -> vec4f {
  let sampled = sample_backdrop(uv);
  return vec4f(mix(sampled.rgb, vec3f(0.16, 0.4, 0.94), 0.18), 1);
}`,
    style: { width: '100%', height: 160 },
  })
}

const core = createDesktopCore('macos')
installDOMGlobals(core)
setFrameEventDispatch(
  createBasicApp(core, globalThis.peachDevice, NativeToggle, Backdrop),
)
