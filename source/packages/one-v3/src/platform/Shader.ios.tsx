import { hostShaders } from './Shader.host'

export const { Shader, ShaderEffect } = hostShaders(true, false, true, {
  nativeLayout: true,
})
