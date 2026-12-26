import { isValue } from '@one/runtime/value/client'
import {
  ShaderSurface,
  type ShaderEffectProps,
  type ShaderMount,
  type ShaderProps,
  type ShaderRenderer,
} from './ShaderSurface'
import type { ShaderLiveContent, ShaderSampling } from './shaderContract'
import type { PeachCore } from '@one/runtime/web/coreContract'

declare global {
  function __peachCall(
    op: 'layerShader',
    node: number,
    source: string | null,
    backdrop: boolean | 'live' | 'content',
    byteLength: number,
    animated: boolean,
  ): boolean | void | Promise<boolean>
  function __peachCall(op: 'layerShaderUniforms', node: number, data: Uint8Array): void
  function __peachCall(
    op: 'layerShaderEffect',
    node: number,
    content: number,
    prepare: boolean,
    active: boolean | string,
  ): void
  function __peachCall(
    op: 'layerShaderBind',
    node: number,
    offset: number,
    value: string,
    components: number,
  ): void
}

const shaderOwners = new Map<number, object>()

function hostNode(element: object): number | undefined {
  return 'node' in element && typeof element.node === 'number' ? element.node : undefined
}

function isCore(value: unknown): value is PeachCore {
  return typeof value === 'object' && value !== null
}

function hostCore(element: object): PeachCore {
  const container = 'container' in element ? element.container : undefined
  const core =
    typeof container === 'object' && container !== null && 'core' in container
      ? container.core
      : undefined
  if (!isCore(core)) throw new Error('a One shader needs a native host element')
  return core
}

function mountShader(
  sampling: ShaderSampling,
  nativeValues: boolean,
  liveContent: ShaderLiveContent = false,
): ShaderMount {
  return (element, wgsl, byteLength) => {
    const node = hostNode(element)
    if (node === undefined) return null
    const attach = (accepted: boolean | void): ShaderRenderer | null => {
      if (accepted === false) return null
      const owner = {}
      shaderOwners.set(node, owner)
      const values = new Map<string, { source: object; id: string; release(): void }>()
      const releaseValue = (key: string) => {
        values.get(key)?.release()
        return values.delete(key)
      }
      // the engine reads the value by its native id each frame
      const valueId = (key: string, value: unknown) => {
        if (!isValue(value)) throw new Error('One shader values must be One values')
        const previous = values.get(key)
        if (previous?.source === value) return previous.id
        releaseValue(key)
        const core = hostCore(element)
        const { id } = value.attach(core)
        values.set(key, {
          source: value,
          id: String(id),
          release: () => value.detach(core),
        })
        return String(id)
      }
      const renderer: ShaderRenderer = {
        draw(data) {
          __peachCall('layerShaderUniforms', node, new Uint8Array(data.buffer))
        },
        setAnimated(active) {
          if (shaderOwners.get(node) === owner)
            __peachCall('layerShader', node, null, false, 0, active)
        },
        dispose() {
          for (const value of values.values()) value.release()
          values.clear()
          if (shaderOwners.get(node) !== owner) return
          shaderOwners.delete(node)
          __peachCall('layerShader', node, null, false, 0, false)
        },
      }
      if (!nativeValues) return renderer
      renderer.bind = (offset, value, components) => {
        const key = `uniform:${offset}`
        if (value)
          __peachCall('layerShaderBind', node, offset, valueId(key, value), components)
        else if (releaseValue(key))
          __peachCall('layerShaderBind', node, offset, '0', components)
      }
      renderer.effect = (content, prepare, active) => {
        const contentNode = hostNode(content)
        if (contentNode === undefined) return
        if (typeof active !== 'object') releaseValue('active')
        __peachCall(
          'layerShaderEffect',
          node,
          contentNode,
          prepare,
          typeof active === 'object' ? valueId('active', active) : active,
        )
      }
      return renderer
    }
    const backdrop = liveContent
      ? 'content'
      : nativeValues && sampling === 'backdrop'
        ? 'live'
        : sampling !== 'none'
    const accepted = __peachCall('layerShader', node, wgsl, backdrop, byteLength, false)
    return accepted instanceof Promise ? accepted.then(attach) : attach(accepted)
  }
}

const mountFallback: ShaderMount = () => null

export function ShaderFallback(props: ShaderProps) {
  return <ShaderSurface {...props} sampling="none" mount={mountFallback} />
}

export function ShaderEffectFallback({
  backdrop: _backdrop,
  children,
  active,
  prepare,
  overflow,
  ...props
}: ShaderEffectProps) {
  return (
    <ShaderSurface
      {...props}
      sampling={children === undefined ? 'backdrop' : 'content'}
      effect={
        children === undefined ? undefined : { children, active, prepare, overflow }
      }
      mount={mountFallback}
    />
  )
}

export function hostShaders(
  nativeValues: boolean,
  nativeTimeOnly = false,
  liveContent: ShaderLiveContent = false,
  { nativeLayout = false } = {},
) {
  const mount = mountShader('none', nativeValues)
  const mountBackdrop = mountShader('backdrop', nativeValues)
  const mountContent = nativeValues
    ? mountShader('content', nativeValues, liveContent)
    : mountFallback

  function Shader(props: ShaderProps) {
    return (
      <ShaderSurface
        {...props}
        sampling="none"
        nativeValues={nativeValues}
        nativeTimeOnly={nativeTimeOnly}
        nativeLayout={nativeLayout}
        mount={mount}
      />
    )
  }

  function ShaderEffect({
    backdrop: _backdrop,
    children,
    active,
    prepare,
    overflow,
    ...props
  }: ShaderEffectProps) {
    if (children === undefined)
      return (
        <ShaderSurface
          {...props}
          sampling="backdrop"
          nativeValues={nativeValues}
          nativeLayout={nativeLayout}
          mount={mountBackdrop}
        />
      )
    // drawing children needs the host to copy them, which only native values hosts do
    return (
      <ShaderSurface
        {...props}
        sampling="content"
        effect={{ children, active, prepare, overflow }}
        nativeValues={nativeValues}
        liveContent={liveContent}
        nativeLayout={nativeLayout}
        mount={mountContent}
      />
    )
  }

  return { Shader, ShaderEffect, ShaderFallback, ShaderEffectFallback }
}
