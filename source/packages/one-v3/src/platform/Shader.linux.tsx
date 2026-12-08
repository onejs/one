import { hostShaders } from './Shader.host'

const shaders = hostShaders(false)
export const Shader = shaders.Shader
export const ShaderEffect = shaders.ShaderEffectFallback
