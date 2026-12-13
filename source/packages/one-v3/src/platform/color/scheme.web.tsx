import { useContext, useLayoutEffect, useRef, useSyncExternalStore } from 'react'
import {
  createSchemeStore,
  SchemeContext,
  schemeKey,
  type MetaThemeProps,
  type Scheme,
  type SchemeProviderProps,
} from './schemeStore'

export type { Scheme, SchemeSetting, UserScheme } from './schemeStore'

function media() {
  return typeof window === 'undefined'
    ? undefined
    : window.matchMedia?.('(prefers-color-scheme: dark)')
}

const store = createSchemeStore({
  read() {
    if (typeof window === 'undefined') return null
    try {
      return window.localStorage.getItem(schemeKey)
    } catch {
      return null
    }
  },
  write(setting) {
    if (typeof window === 'undefined') return
    try {
      window.localStorage.setItem(schemeKey, setting)
    } catch {
      return
    }
  },
  system: () => (media()?.matches ? 'dark' : 'light'),
  subscribeSystem(listener) {
    const query = media()
    query?.addEventListener('change', listener)
    return () => query?.removeEventListener('change', listener)
  },
  serverSnapshot: true,
})

export const {
  getSystemScheme,
  getUserScheme,
  onUserSchemeChange,
  setUserScheme,
  useSystemScheme,
  useUserScheme,
} = store

const themeClass = (scheme: Scheme) => 't_' + scheme
const scriptValue = (value: unknown) => JSON.stringify(value).replaceAll('<', '\\u003c')

function schemeBootstrap(force: Scheme | undefined, fallback?: Scheme) {
  const system =
    "window.matchMedia('(prefers-color-scheme: dark)').matches?'dark':'light'"
  if (force) return 'const t=' + scriptValue(force) + ';'
  const stored = scriptValue(schemeKey)
  const hint = fallback
    ? 'if(e===null){e=' +
      scriptValue(fallback) +
      ';localStorage.setItem(' +
      stored +
      ',e)}'
    : ''
  return (
    'let e=null;try{e=localStorage.getItem(' +
    stored +
    ');' +
    hint +
    "}catch{}const t=e==='dark'||e==='light'?e:(" +
    (fallback ? "e==='system'?(" + system + '):' + scriptValue(fallback) : system) +
    ');'
  )
}

const subscribeNever = () => () => {}

// the bootstrap scripts only matter before first paint: render them into server
// html and its hydration, never in a fresh client render (react warns on those)
const useRenderingServerHtml = () =>
  useSyncExternalStore(
    subscribeNever,
    () => false,
    () => true,
  )

export function SchemeProvider({
  children,
  getClassName = themeClass,
  defaultScheme,
  forceScheme,
}: SchemeProviderProps) {
  const { value } = useUserScheme()
  const serverHtml = useRenderingServerHtml()
  const light = getClassName('light')
  const dark = getClassName('dark')
  useLayoutEffect(
    () => store.applyProvider(forceScheme, defaultScheme),
    [forceScheme, defaultScheme],
  )
  useLayoutEffect(() => {
    const isDark = (forceScheme ?? getUserScheme().value) === 'dark'
    const classes = document.documentElement.classList
    classes.remove(isDark ? light : dark)
    classes.add(isDark ? dark : light)
  }, [light, dark, forceScheme, value])

  const script =
    '(()=>{' +
    schemeBootstrap(forceScheme, defaultScheme) +
    'const c=document.documentElement.classList;const a=' +
    scriptValue(light) +
    ';const b=' +
    scriptValue(dark) +
    ";c.remove(a,b);c.add(t==='dark'?b:a)})()"
  return (
    <SchemeContext value={forceScheme}>
      {serverHtml && (
        <script suppressHydrationWarning dangerouslySetInnerHTML={{ __html: script }} />
      )}
      {children}
    </SchemeContext>
  )
}

export function MetaTheme({ color, darkColor, lightColor }: MetaThemeProps) {
  const { value } = useUserScheme()
  const forced = useContext(SchemeContext)
  const serverHtml = useRenderingServerHtml()
  const metaRef = useRef<HTMLMetaElement>(null)
  const resolved = color ?? (value === 'dark' ? darkColor : lightColor)

  useLayoutEffect(() => {
    // react 19 may append a fresh <meta> when the pre-hydration script mutated
    // the ssr one's content; drop duplicates so safari reads the live tag
    const active = metaRef.current
    if (!active) return
    for (const node of document.querySelectorAll('meta[name="theme-color"]')) {
      if (node !== active) node.remove()
    }
  }, [resolved])

  const script =
    '(()=>{' +
    schemeBootstrap(forced) +
    "document.getElementById('vxrn-theme-color')?.setAttribute('content'," +
    (color === undefined
      ? "t==='dark'?" + scriptValue(darkColor) + ':' + scriptValue(lightColor)
      : scriptValue(color)) +
    ')})()'
  return (
    <>
      <meta
        ref={metaRef}
        suppressHydrationWarning
        id="vxrn-theme-color"
        name="theme-color"
        content={resolved}
      />
      {serverHtml && (
        <script
          suppressHydrationWarning
          id="meta-theme-hydrate"
          dangerouslySetInnerHTML={{ __html: script }}
        />
      )}
    </>
  )
}
