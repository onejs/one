import type { CodeTheme, CodeThemeMode } from './types'

export const LIGHT_CODE_THEME: CodeTheme = Object.freeze({
  name: 'one-light',
  appearance: 'light',
  background: '#f8f9fb',
  headerBackground: '#f1f3f6',
  border: 'rgba(0, 0, 0, 0.09)',
  foreground: '#24292f',
  lineNumber: '#8c959f',
  highlightLine: 'rgba(245, 202, 5, 0.16)',
  insertedBackground: 'rgba(26, 127, 55, 0.11)',
  insertedHighlight: 'rgba(26, 127, 55, 0.24)',
  deletedBackground: 'rgba(207, 34, 46, 0.11)',
  deletedHighlight: 'rgba(207, 34, 46, 0.24)',
  scopes: Object.freeze({
    keyword: '#cf222e',
    string: '#0a3069',
    number: '#0550ae',
    comment: '#6e7781',
    function: '#6639ba',
    type: '#0550ae',
    property: '#116329',
    tag: '#116329',
    attribute: '#0550ae',
    operator: '#cf222e',
    punctuation: '#57606a',
    inserted: '#116329',
    deleted: '#cf222e',
  }),
})

export const DARK_CODE_THEME: CodeTheme = Object.freeze({
  name: 'one-dark',
  appearance: 'dark',
  background: '#16181d',
  headerBackground: '#1d2027',
  border: 'rgba(255, 255, 255, 0.11)',
  foreground: '#e6edf3',
  lineNumber: '#6e7681',
  highlightLine: 'rgba(245, 202, 5, 0.12)',
  insertedBackground: 'rgba(46, 160, 67, 0.16)',
  insertedHighlight: 'rgba(46, 160, 67, 0.34)',
  deletedBackground: 'rgba(248, 81, 73, 0.16)',
  deletedHighlight: 'rgba(248, 81, 73, 0.34)',
  scopes: Object.freeze({
    keyword: '#ff7b72',
    string: '#a5d6ff',
    number: '#79c0ff',
    comment: '#8b949e',
    function: '#d2a8ff',
    type: '#ffa657',
    property: '#7ee787',
    tag: '#7ee787',
    attribute: '#79c0ff',
    operator: '#ff7b72',
    punctuation: '#8b949e',
    inserted: '#7ee787',
    deleted: '#ffa198',
  }),
})

export function resolveCodeTheme(
  theme: CodeThemeMode | undefined,
  dark: boolean,
): CodeTheme {
  if (!theme || theme === 'auto') return dark ? DARK_CODE_THEME : LIGHT_CODE_THEME
  if (theme === 'dark') return DARK_CODE_THEME
  if (theme === 'light') return LIGHT_CODE_THEME
  return theme
}

const EXTENSION_TO_LANG: Record<string, string> = {
  ts: 'tsx',
  tsx: 'tsx',
  mts: 'typescript',
  cts: 'typescript',
  js: 'jsx',
  jsx: 'jsx',
  mjs: 'javascript',
  cjs: 'javascript',
  swift: 'swift',
  rs: 'rust',
  c: 'c',
  h: 'c',
  cpp: 'cpp',
  cc: 'cpp',
  cxx: 'cpp',
  hpp: 'cpp',
  m: 'objc',
  mm: 'objc',
  kt: 'kotlin',
  kts: 'kotlin',
  java: 'java',
  go: 'go',
  zig: 'zig',
  py: 'python',
  rb: 'ruby',
  sh: 'bash',
  bash: 'bash',
  zsh: 'bash',
  json: 'json',
  jsonc: 'jsonc',
  css: 'css',
  scss: 'scss',
  html: 'html',
  xml: 'xml',
  svg: 'xml',
  sql: 'sql',
  yml: 'yaml',
  yaml: 'yaml',
  toml: 'toml',
  diff: 'diff',
  patch: 'diff',
  md: 'markdown',
  mdx: 'markdown',
  gql: 'graphql',
  graphql: 'graphql',
}

export function inferLanguageFromPath(path?: string): string | undefined {
  if (!path) return undefined
  const dot = path.lastIndexOf('.')
  if (dot < 0 || dot === path.length - 1) return undefined
  return EXTENSION_TO_LANG[path.slice(dot + 1).toLowerCase()]
}
