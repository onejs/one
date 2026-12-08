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
