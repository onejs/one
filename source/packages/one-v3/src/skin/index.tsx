import {
  Component,
  createElement,
  createRef,
  use,
  type ReactElement,
  type ReactNode,
} from 'react'
import { trackInputModality } from '../ui/primitives/inputModality'
import { SkinContext, SkinMotionContext, SkinShaderContext } from './context'
import { captureSkinFrame, prewarmSkinShaders } from './frameSwap'
import { SkinShader } from './SkinShader'
import { playSkinSound } from './skinSoundPlayer'
import { SkinSoundContext } from './useSkinCues'
import type { CSSProperties } from '../jsx'
import type { Skin } from './types'

export { loadSkinBundle } from './bundle'
export { useSkin } from './context'
export { Skinned, type SkinnedState } from './Skinned'
export { defineSkin } from './compile'
import { SkinMotion } from './useSkinMotion'
export { useSkinMotion } from './useSkinMotion'
export type * from './types'

// a skin's focus-visible state reads the tracked modality
trackInputModality()

type SkinProviderProps = {
  skin: Skin | null | undefined
  children?: ReactNode
}

class SkinFrame extends Component<SkinProviderProps, object, (() => void) | null> {
  private readonly stylesheet = createRef<HTMLStyleElement>()

  componentDidMount() {
    prewarmSkinShaders(this.props.skin)
  }

  getSnapshotBeforeUpdate(previous: SkinProviderProps) {
    if ((previous.skin?.id ?? null) !== (this.props.skin?.id ?? null))
      return captureSkinFrame(this.stylesheet.current) ?? null
    return null
  }

  componentDidUpdate(
    previous: SkinProviderProps,
    _state: object,
    present: (() => void) | null,
  ) {
    if ((previous.skin?.id ?? null) !== (this.props.skin?.id ?? null))
      prewarmSkinShaders(this.props.skin)
    present?.()
  }

  render() {
    const { skin, children } = this.props
    return createElement(
      SkinContext,
      { value: skin ?? null },
      createElement(
        'style',
        {
          ref: this.stylesheet,
          href: skin ? `one-skin-${skin.id}` : 'one-skin-none',
          precedence: 'one-skin',
        },
        skin?.css ?? '',
      ),
      createElement(
        SkinShaderContext,
        { value: SkinShader },
        createElement(SkinMotionContext, { value: SkinMotion }, children),
      ),
    )
  }
}

// the same sheet joins the document in react dom and the cascade in the core
export function SkinProvider({ skin, children }: SkinProviderProps): ReactElement {
  const play = use(SkinSoundContext) ?? playSkinSound
  return createElement(
    SkinFrame,
    { skin },
    createElement(SkinSoundContext, { value: play }, children),
  )
}

// text drawn from one of the skin's bitmap fonts, one glyph per character;
// the string itself stays the element's accessible label
export function SkinText({
  font,
  text,
  style,
  className,
}: {
  font: string
  text: string
  style?: CSSProperties
  className?: string
}): ReactElement {
  const skin = use(SkinContext)
  const bitmap = skin?.fonts.get(font)
  if (!bitmap) return createElement('span', { style, className }, text)
  return createElement(
    'span',
    {
      style: {
        display: 'inline-flex',
        verticalAlign: 'top',
        whiteSpace: 'pre',
        ...style,
      },
      className,
      'aria-label': text,
      role: 'img',
    },
    ...[...text].map((character, index) =>
      createElement('span', {
        key: index,
        className: bitmap.className,
        'data-glyph': String(bitmap.glyph(character)),
        'aria-hidden': true,
      }),
    ),
  )
}
