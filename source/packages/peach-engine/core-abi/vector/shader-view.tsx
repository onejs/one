import { observeDrawing } from '@one/runtime/globals/observe-drawing'
import { Vector } from '@one/runtime/web/react-client'
import { useCallback, useMemo, useSyncExternalStore } from 'react'
import { shaderContent, shaderSource, type ShaderUniforms } from './shader-content'
import type { StyleProp, ViewStyle } from 'react-native'

type ShaderUniformSource = {
  readonly value: ShaderUniforms
  get(): ShaderUniforms
  addListener(id: number, changed: (value: ShaderUniforms) => void): void
  removeListener(id: number): void
}
export type ShaderViewProps = {
  source: string
  uniforms: ShaderUniforms | ShaderUniformSource
  width: number
  height: number
  style?: StyleProp<ViewStyle>
}

function isUniformSource(
  uniforms: ShaderViewProps['uniforms'],
): uniforms is ShaderUniformSource {
  return typeof uniforms.get === 'function'
}

export function ShaderView({ source, uniforms, width, height, style }: ShaderViewProps) {
  const subscribe = useCallback(
    (changed: () => void) => {
      if (!isUniformSource(uniforms)) return () => {}
      return observeDrawing([uniforms], changed)
    },
    [uniforms],
  )
  const snapshot = useCallback(
    () => (isUniformSource(uniforms) ? uniforms.get() : uniforms),
    [uniforms],
  )
  const values = useSyncExternalStore(subscribe, snapshot, snapshot)
  const code = useMemo(() => shaderSource(source), [source])
  const content = useMemo(
    () => shaderContent(code, values, width, height),
    [code, values, width, height],
  )
  return (
    <Vector
      rnStyle={[{ width, height, pointerEvents: 'none' }, style]}
      vector={content}
    />
  )
}
