import { useMemo } from 'react'
import { mountGPUShader } from './shaderGPU'
import {
  ShaderSurface,
  type ShaderEffectProps,
  type ShaderMount,
  type ShaderProps,
} from './ShaderSurface'

function mountShader(backdrop?: ShaderEffectProps['backdrop']): ShaderMount {
  return (element, wgsl, size, signal) =>
    mountGPUShader(element, wgsl, size, signal, backdrop)
}

const mount = mountShader()
const mountFallback: ShaderMount = () => null

export function Shader(props: ShaderProps) {
  return <ShaderSurface {...props} sampling="none" mount={mount} />
}

export function ShaderEffect({
  backdrop,
  children,
  active,
  prepare,
  overflow,
  ...props
}: ShaderEffectProps) {
  const mountEffect = useMemo(
    () => (backdrop ? mountShader(backdrop) : mountFallback),
    [backdrop],
  )
  // a browser cannot copy DOM children to a texture, so they draw as they are
  if (children !== undefined)
    return (
      <ShaderSurface
        {...props}
        sampling="content"
        effect={{ children, active, prepare, overflow }}
        mount={mountFallback}
      />
    )
  return <ShaderSurface {...props} sampling="backdrop" mount={mountEffect} />
}
