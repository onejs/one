import type {
  AllHTMLAttributes,
  AriaAttributes,
  CSSProperties as ReactCSS,
  Key,
  ReactNode,
  Ref,
  JSX as ReactJSX,
} from 'react'
import type { Attribute, CSSProperty, HTMLTag, SVGAttribute, SVGTag } from "./capabilities/manifest.generated.js"
import type { MotionStyle } from "./platform/valueContract.js"
import type { DOM } from "./dom/portableDom.js"

export type CSSProperties = {
  [Property in CSSProperty]?: Property extends keyof ReactCSS
    ? ReactCSS[Property]
    : string | number | undefined
} & { [property: `--${string}`]: string | number | undefined }

declare global {
  // `one/env/universal` adds `portable: true`, narrowing style(), JSX and UI
  // part props to what every One platform supports; web programs keep full DOM
  // and CSS types
  interface OneStyleEnvironment {}
  // lib.dom fills these in; a program without it still compiles the web branches below
  interface HTMLElementTagNameMap {}
  interface SVGElementTagNameMap {}
}

// the CSS properties style() accepts in this program
export type StyleCSSProperties = OneStyleEnvironment extends { portable: true }
  ? CSSProperties
  : ReactCSS & { [property: `--${string}`]: string | number | undefined }

type DataAttributes = { [key: `data-${string}`]: string | number | boolean | undefined }

type WebElementByTag = {
  dialog: HTMLDialogElement
  form: HTMLFormElement
  img: HTMLImageElement
  input: HTMLInputElement
  select: HTMLSelectElement
  textarea: HTMLTextAreaElement
  video: HTMLVideoElement
}

type EventElement<Tag> = OneStyleEnvironment extends { portable: true }
  ? Tag extends keyof DOM.ElementByTag ? DOM.ElementByTag[Tag] : DOM.Element
  : Tag extends keyof WebElementByTag ? WebElementByTag[Tag]
  : Tag extends SVGTag & keyof SVGElementTagNameMap ? SVGElementTagNameMap[Tag]
  : HTMLElement

// web refs name the exact element so host props spread into react-dom elements
type RefElement<Tag> = OneStyleEnvironment extends { portable: true }
  ? EventElement<Tag>
  : Tag extends keyof HTMLElementTagNameMap ? HTMLElementTagNameMap[Tag]
  : Tag extends keyof SVGElementTagNameMap ? SVGElementTagNameMap[Tag]
  : HTMLElement

type Handler<Target, Payload> = {
  bivarianceHack(event: DOM.Event<Target> & Payload): void
}['bivarianceHack']

type Payload<Name> =
  Name extends `on${'Pointer' | 'GotPointer' | 'LostPointer'}${string}` ? DOM.PointerEvent
  : Name extends `on${'Click' | 'DoubleClick' | 'AuxClick' | 'ContextMenu' | 'Mouse'}${string}` ? DOM.MouseEvent
  : Name extends `onKey${string}` ? Omit<DOM.KeyboardEvent, 'isComposing'> & {
      readonly isComposing?: boolean
      readonly nativeEvent: KeyboardEvent
    }
  : Name extends `onTouch${string}` ? DOM.TouchEvent
  : Name extends 'onScroll' | 'onScrollCapture' | 'onScrollEnd' | 'onScrollEndCapture' ? DOM.ScrollEvent
  : Name extends `onWheel${string}` ? DOM.WheelEvent
  : Name extends `on${'Focus' | 'Blur'}${string}` ? DOM.FocusEvent
  : Name extends `onPaste${string}` ? DOM.ClipboardEvent
  : Name extends `onComposition${string}` ? { readonly data: string }
  : Name extends `on${'BeforeInput' | 'Input'}${string}` ? { readonly nativeEvent: InputEvent }
  : Name extends `onSubmit${string}` ? { readonly nativeEvent: SubmitEvent }
  : Name extends `on${'BeforeToggle' | 'Toggle'}${string}` ? { readonly nativeEvent: ToggleEvent }
  : Name extends `onAnimation${string}` ? DOM.AnimationEvent
  : Name extends `onTransition${string}` ? DOM.TransitionEvent
  : unknown

type Events<Tag> = {
  [Name in Extract<Attribute, `on${string}`>]?: Handler<EventElement<Tag>, Payload<Name> & (
    Name extends 'onChange' | 'onChangeCapture' ? { readonly target: EventElement<Tag> } : unknown
  )> | undefined
}

type HostProps<Tag extends HTMLTag | SVGTag> =
  Pick<ReactJSX.IntrinsicElements[Tag], Extract<keyof ReactJSX.IntrinsicElements[Tag],
    Exclude<Attribute, `on${string}` | 'style' | 'motion'> | (Tag extends SVGTag ? SVGAttribute : never)
  >> &
  Pick<AriaAttributes, Extract<Attribute, keyof AriaAttributes>> &
  DataAttributes & Events<Tag> & {
    children?: ReactNode
    key?: Key | null | undefined
    ref?: Ref<RefElement<Tag>> | undefined
    style?: StyleCSSProperties | undefined
    motion?: MotionStyle | undefined
  }

// the base element props One UI parts accept: portable attributes and events
// under `one/env/universal`, full HTML attributes in web programs
export type PartElementProps = OneStyleEnvironment extends { portable: true }
  ? Pick<AllHTMLAttributes<DOM.Element>, Extract<keyof AllHTMLAttributes<DOM.Element>,
      Exclude<Attribute, `on${string}` | 'style' | 'motion'>
    >> &
    Pick<AriaAttributes, Extract<Attribute, keyof AriaAttributes>> &
    DataAttributes & Events<string> & {
      children?: ReactNode
      ref?: Ref<DOM.Element> | undefined
      style?: StyleCSSProperties | undefined
      motion?: MotionStyle | undefined
    }
  : Omit<AllHTMLAttributes<HTMLElement>, 'style'> &
    DataAttributes & {
      ref?: Ref<HTMLElement> | undefined
      style?: StyleCSSProperties | undefined
      motion?: MotionStyle | undefined
    }

export namespace JSX {
  type ElementType = ReactJSX.ElementType
  interface Element extends ReactJSX.Element {}
  interface ElementClass extends ReactJSX.ElementClass {}
  interface ElementAttributesProperty extends ReactJSX.ElementAttributesProperty {}
  interface ElementChildrenAttribute extends ReactJSX.ElementChildrenAttribute {}
  type LibraryManagedAttributes<C, P> = ReactJSX.LibraryManagedAttributes<C, P>
  interface IntrinsicAttributes extends ReactJSX.IntrinsicAttributes {}
  interface IntrinsicClassAttributes<T> extends ReactJSX.IntrinsicClassAttributes<T> {}
  type IntrinsicElements = { [Tag in HTMLTag | SVGTag]: HostProps<Tag> }
}

