import { hostShaders } from './Shader.host'

export const { Shader, ShaderEffect } = hostShaders(false, true, false, {
  nativeLayout: true,
})
