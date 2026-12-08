import { createContext, createElement, use } from 'react'
import type { SkinShader } from './SkinShader'
import type { Skin } from './types'
import type { SkinMotion } from './useSkinMotion'
import type { ComponentProps } from 'react'

export const SkinContext = /* @__PURE__ */ createContext<Skin | null>(null)
export const SkinShaderContext = /* @__PURE__ */ createContext<typeof SkinShader | null>(
  null,
)

// the provider hands parts its spring, so pages without a skin never load values
export const SkinMotionContext = /* @__PURE__ */ createContext<typeof SkinMotion | null>(
  null,
)

export function SkinLayerShader(props: ComponentProps<typeof SkinShader>) {
  const Shader = use(SkinShaderContext)
  return Shader && createElement(Shader, props)
}

export function useSkin(): Skin | null {
  return use(SkinContext)
}
