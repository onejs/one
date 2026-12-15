import type { Program } from '@one/bundler/oxc'

// the standalone compiler and language service expose different OXC enum types
export type SourceParsers = {
  visitorKeys: typeof import('@one/bundler/oxc').visitorKeys
  scanStylesheet: typeof import('@one/bundler/css-syntax').scanStylesheet
  parseSync(
    file: string,
    source: string,
    options?: { lang: 'jsx' },
  ): {
    program: Program
    errors: { message: string; labels: { start: number }[] }[]
    comments: { value: string }[]
    module: {
      staticImports: {
        moduleRequest: { value: string; start: number }
        entries: { isType: boolean; localName: { value: string } }[]
      }[]
      staticExports: {
        entries: { isType: boolean; exportName: { kind: string; name: string | null } }[]
      }[]
    }
  }
}

export type Target =
  | 'shared'
  | 'web'
  | 'native'
  | 'ios'
  | 'android'
  | 'macos'
  | 'linux'
  | 'windows'
export type FileTarget = Exclude<Target, 'shared'> | 'desktop'

export type Fix = { start: number; end: number; text: string }
export type Report = (
  code: string,
  offset: number,
  message: string,
  hint?: string,
  fix?: Fix,
  severity?: Diagnostic['severity'],
) => void

export type Diagnostic = {
  code: string
  severity: 'error' | 'warning'
  file: string
  line: number
  column: number
  message: string
  hint?: string
  fix?: Fix
}
