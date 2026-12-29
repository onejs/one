interface OneEnvVariables {
  // Server
  /** Set the port for both dev and serve. Lower priority than --port CLI flag. */
  ONE_PORT: string
  /** Override the port for both dev and serve. Takes precedence over --port and ONE_PORT. */
  ONE_FORCE_PORT: string

  // Core One variables
  /** Random number for each production build, or stable per dev server run. Useful for cache keys. */
  ONE_CACHE_KEY: string
  /** The app block of one.config.ts as JSON; read it through AppInfo */
  ONE_APP?: string
  /** Current running server URL in development, e.g. "http://0.0.0.0:8081". Set this yourself for production. */
  ONE_SERVER_URL: string
  /** "ssr", "ssg", or "spa" based on your defaultRenderMode setting */
  ONE_DEFAULT_RENDER_MODE: 'ssr' | 'ssg' | 'spa'
  /** The render mode of the current page being rendered. Set before the setup file runs so you can conditionally skip setup logic for certain modes. */
  ONE_RENDER_MODE: 'ssr' | 'ssg' | 'spa'

  // Platform detection
  /** "client" for client-side web, "ssr" for server-side web, or a native platform */
  VITE_ENVIRONMENT: 'client' | 'ssr' | 'ios' | 'android' | 'macos' | 'linux'
  /** "1" for native platforms, "" for web (client and SSR). Truthy/falsy for tree-shaking native-only code. */
  VITE_NATIVE: '' | '1'
  /** "web" for web builds, or a native platform. The One platform contract. */
  ONE_PLATFORM: 'web' | 'ios' | 'android' | 'macos' | 'linux' | 'windows'
  /** Runtime selected for the web server. */
  ONE_DEPLOY_TARGET?: 'node' | 'cloudflare'
  /** Expo-compatible native platform. Undefined on web. */
  EXPO_OS: 'ios' | 'android' | 'macos' | 'linux'

  // React Native (available in native builds)
  /** The React Native version string */
  REACT_NATIVE_VERSION: string
  /** "ios" or "android" in native builds */
  REACT_NATIVE_PLATFORM: 'ios' | 'android'
  /** Dev server port for React Native */
  REACT_NATIVE_SERVER_PUBLIC_PORT: string
}
// a global declaration file: no top-level import or export, so these
// interfaces merge with bun and node, and the module declarations below are
// ambient rather than augmentations.

declare namespace One {
  type CSSProperties = import("./src/jsx.js").CSSProperties
  type Element = import("./src/dom/portableDom.js").DOM.Element
  type Event<Target extends Element = Element> = import("./src/dom/portableDom.js").DOM.Event<Target>
}

declare namespace NodeJS {
  interface ProcessEnv extends Partial<OneEnvVariables> {
    [key: string]: string | undefined
  }

  interface Process {
    env: ProcessEnv
  }
}

declare var process: NodeJS.Process

interface ImportMetaEnv extends Partial<OneEnvVariables> {
  MODE: string
  BASE_URL: string
  PROD: boolean
  DEV: boolean
  SSR: boolean
}

interface ImportGlobOptions<
  Eager extends boolean,
  AsType extends string,
> {
  as?: AsType
  eager?: Eager
  import?: string
  query?: string | Record<string, string | number | boolean | undefined>
  exhaustive?: boolean
  base?: string
}

interface ImportGlobFunction {
  <T = string>(
    glob: string | string[],
    options: ImportGlobOptions<true, string> & {
      eager: true
      query: '?raw' | '?url'
    },
  ): Record<string, T>
  <T = string>(
    glob: string | string[],
    options: ImportGlobOptions<false, string> & {
      eager?: false
      query: '?raw' | '?url'
    },
  ): Record<string, () => Promise<T>>
  <T = unknown>(
    glob: string | string[],
    options: ImportGlobOptions<true, string> & { eager: true },
  ): Record<string, T>
  <T = unknown>(
    glob: string | string[],
    options?: ImportGlobOptions<boolean, string>,
  ): Record<string, () => Promise<T>>
}

interface ImportMeta {
  readonly env: ImportMetaEnv
  glob: ImportGlobFunction
}

declare module '*?raw' {
  const src: string
  export default src
}

declare module '*?url' {
  const src: string
  export default src
}

declare module '*?url&no-inline' {
  const src: string
  export default src
}

// environment guard imports, side-effect only
declare module 'server-only' {}
declare module 'client-only' {}
declare module 'native-only' {}
declare module 'web-only' {}

// stylesheet imports load for their side effect
declare module '*.module.css' {
  const classes: Readonly<Record<string, string>>
  export default classes
}
declare module '*.css' {}

declare module '*?imagedata' {
  const imageData: import("./src/imageDataContract.js").ImageData
  export default imageData
}

declare module '*.apng' {
  const url: string
  export default url
}

declare module '*.bmp' {
  const url: string
  export default url
}

declare module '*.png' {
  const url: string
  export default url
}

declare module '*.jpg' {
  const url: string
  export default url
}

declare module '*.jpeg' {
  const url: string
  export default url
}

declare module '*.jfif' {
  const url: string
  export default url
}

declare module '*.pjpeg' {
  const url: string
  export default url
}

declare module '*.pjp' {
  const url: string
  export default url
}

declare module '*.gif' {
  const url: string
  export default url
}

declare module '*.svg' {
  const url: string
  export default url
}

declare module '*.ico' {
  const url: string
  export default url
}

declare module '*.webp' {
  const url: string
  export default url
}

declare module '*.avif' {
  const url: string
  export default url
}

declare module '*.cur' {
  const url: string
  export default url
}

declare module '*.jxl' {
  const url: string
  export default url
}

declare module '*.mp4' {
  const url: string
  export default url
}

declare module '*.webm' {
  const url: string
  export default url
}

declare module '*.ogg' {
  const url: string
  export default url
}

declare module '*.mp3' {
  const url: string
  export default url
}

declare module '*.wav' {
  const url: string
  export default url
}

declare module '*.flac' {
  const url: string
  export default url
}

declare module '*.aac' {
  const url: string
  export default url
}

declare module '*.opus' {
  const url: string
  export default url
}

declare module '*.mov' {
  const url: string
  export default url
}

declare module '*.m4a' {
  const url: string
  export default url
}

declare module '*.vtt' {
  const url: string
  export default url
}

declare module '*.woff' {
  const url: string
  export default url
}

declare module '*.woff2' {
  const url: string
  export default url
}

declare module '*.eot' {
  const url: string
  export default url
}

declare module '*.ttf' {
  const url: string
  export default url
}

declare module '*.otf' {
  const url: string
  export default url
}

declare module '*.webmanifest' {
  const url: string
  export default url
}

declare module '*.pdf' {
  const url: string
  export default url
}

declare module '*.txt' {
  const url: string
  export default url
}

declare module '*.glb' {
  const url: string
  export default url
}

declare module '*.gltf' {
  const url: string
  export default url
}

declare module '*.usdz' {
  const url: string
  export default url
}

declare module '*.hdr' {
  const url: string
  export default url
}

declare module '*.exr' {
  const url: string
  export default url
}

declare module '*.ktx2' {
  const url: string
  export default url
}
