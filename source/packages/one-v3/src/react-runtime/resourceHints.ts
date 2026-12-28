import { isTag } from './domNodes'

type Options = Record<string, unknown> | null | undefined

// what react-dom's preconnect, preload, preinit and requestFormReset call, under its own names
export type HintDispatcher = {
  r(form: unknown): void
  D(href: string): void
  C(href: string, crossOrigin?: string | null): void
  L(href: string, as: string, options?: Options): void
  m(href: string, options?: Options): void
  X(src: string, options?: Options): void
  S(href: string, precedence?: string, options?: Options): void
  M(src: string, options?: Options): void
}

const quote = (value: string) => `"${CSS.escape(value)}"`

function addToHead(
  tag: 'link' | 'script',
  attributes: Record<string, unknown>,
  present: string,
  place = (element: Element) => document.head.append(element),
) {
  if (typeof document === 'undefined' || document.querySelector(present)) return
  const element = document.createElement(tag)
  for (const [name, value] of Object.entries(attributes))
    if (value != null && value !== false)
      element.setAttribute(name, value === true ? '' : String(value))
  place(element)
}

function placeStylesheet(sheet: Element, precedence: string) {
  const sheets = document.querySelectorAll(
    'link[rel="stylesheet"][data-precedence], style[data-precedence]',
  )
  const last = sheets[sheets.length - 1]
  const same = [...sheets].findLast(
    (each) => each.getAttribute('data-precedence') === precedence,
  )
  const previous = same ?? last
  if (previous) previous.after(sheet)
  else document.head.prepend(sheet)
}

function addScript(src: string, attributes: Record<string, unknown>) {
  if (src)
    addToHead('script', { src, async: true, ...attributes }, `script[src=${quote(src)}]`)
}

export function hintDispatcher(next: HintDispatcher): HintDispatcher {
  return {
    r(form) {
      if (isTag(form, 'form')) queueMicrotask(() => form.reset())
      else next.r(form)
    },
    D(href) {
      next.D(href)
      if (href)
        addToHead(
          'link',
          { rel: 'dns-prefetch', href },
          `link[rel="dns-prefetch"][href=${quote(href)}]`,
        )
    },
    C(href, crossOrigin) {
      next.C(href, crossOrigin)
      if (href)
        addToHead(
          'link',
          { rel: 'preconnect', href, crossOrigin },
          `link[rel="preconnect"][href=${quote(href)}]` +
            (typeof crossOrigin === 'string'
              ? `[crossorigin=${quote(crossOrigin)}]`
              : ''),
        )
    },
    L(href, as, options) {
      next.L(href, as, options)
      if (!href || !as) return
      const { imageSrcSet, imageSizes } = options ?? {}
      const responsive = as === 'image' && typeof imageSrcSet === 'string' && imageSrcSet
      let present = `link[rel="preload"][as=${quote(as)}]`
      if (responsive) {
        present += `[imagesrcset=${quote(responsive)}]`
        if (typeof imageSizes === 'string') present += `[imagesizes=${quote(imageSizes)}]`
      } else present += `[href=${quote(href)}]`
      if (as === 'style') present += `, link[rel="stylesheet"][href=${quote(href)}]`
      if (as === 'script') present += `, script[src=${quote(href)}]`
      addToHead(
        'link',
        { rel: 'preload', href: responsive ? undefined : href, as, ...options },
        present,
      )
    },
    m(href, options) {
      next.m(href, options)
      if (href)
        addToHead(
          'link',
          { rel: 'modulepreload', href, ...options },
          `link[rel="modulepreload"][href=${quote(href)}], script[src=${quote(href)}]`,
        )
    },
    X(src, options) {
      next.X(src, options)
      addScript(src, { ...options })
    },
    S(href, precedence = 'default', options) {
      next.S(href, precedence, options)
      if (href)
        addToHead(
          'link',
          { rel: 'stylesheet', href, 'data-precedence': precedence, ...options },
          `link[rel="stylesheet"][href=${quote(href)}]`,
          (sheet) => placeStylesheet(sheet, precedence),
        )
    },
    M(src, options) {
      next.M(src, options)
      addScript(src, { type: 'module', ...options })
    },
  }
}
