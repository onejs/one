import { memo, useMemo } from 'react'
import { inferLanguageFromPath, resolveCodeTheme } from '../code/themes'
import { style as oneStyle } from '../style'
import { useCodeDark } from './codeEnv'
import { useCodeRows } from './useCodeRows'
import { useInlineCodeWindow } from './useInlineCodeWindow'
import type { CodeLine, CodeTheme, CodeThemeMode } from '../code/types'
import type { CSSProperties } from '../jsx'

export type CodeProps = {
  code: string
  language?: string
  theme?: CodeThemeMode
  fileName?: string
  showLineNumbers?: boolean
  highlightLines?: readonly number[]
  streaming?: boolean
  style?: CSSProperties
}

const frameStyle = oneStyle({
  display: 'flex',
  flexDirection: 'column',
  borderRadius: 10,
  borderWidth: 1,
  borderStyle: 'solid',
  overflow: 'hidden',
})

const headerStyle = oneStyle({
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'center',
  justifyContent: 'space-between',
  paddingTop: 8,
  paddingBottom: 8,
  paddingLeft: 14,
  paddingRight: 14,
  borderTopWidth: 0,
  borderRightWidth: 0,
  borderBottomWidth: 1,
  borderLeftWidth: 0,
  borderStyle: 'solid',
})

const headerTextStyle = oneStyle({
  fontFamily: 'ui-monospace, Menlo, Consolas, monospace',
  fontSize: 12,
  lineHeight: '16px',
})

const bodyStyle = oneStyle({
  display: 'flex',
  flexDirection: 'column',
  paddingTop: 12,
  paddingBottom: 12,
  overflowX: 'auto',
})

const lineStyle = oneStyle({
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'baseline',
  paddingLeft: 14,
  paddingRight: 14,
  minHeight: 20,
})

const lineNumberStyle = oneStyle({
  fontFamily: 'ui-monospace, Menlo, Consolas, monospace',
  fontSize: 12,
  lineHeight: '20px',
  minWidth: 32,
  paddingRight: 12,
  textAlign: 'right',
  userSelect: 'none',
  flexShrink: 0,
})

const lineCodeStyle = oneStyle({
  fontFamily: 'ui-monospace, Menlo, Consolas, monospace',
  fontSize: 13,
  lineHeight: '20px',
  whiteSpace: 'pre',
})

const CodeLineRow = memo(function CodeLineRow({
  tokens,
  lineNo,
  highlighted,
  showLineNumbers,
  theme,
}: {
  tokens: CodeLine
  lineNo: number
  highlighted: boolean
  showLineNumbers: boolean
  theme: CodeTheme
}) {
  return (
    <div
      {...lineStyle}
      style={highlighted ? { backgroundColor: theme.highlightLine } : undefined}
    >
      {showLineNumbers ? (
        <span {...lineNumberStyle} style={{ color: theme.lineNumber }}>
          {lineNo}
        </span>
      ) : null}
      <span {...lineCodeStyle} style={{ color: theme.foreground }}>
        {tokens.length
          ? tokens.map((token, index) =>
              token.scope === 'plain' ? (
                token.text
              ) : (
                <span key={index} style={{ color: theme.scopes[token.scope] }}>
                  {token.text}
                </span>
              ),
            )
          : ' '}
      </span>
    </div>
  )
})

export const Code = memo(function Code({
  code,
  language,
  theme = 'auto',
  fileName,
  showLineNumbers = false,
  highlightLines,
  style,
}: CodeProps) {
  const dark = useCodeDark()
  const resolvedTheme = useMemo(() => resolveCodeTheme(theme, dark), [theme, dark])
  const resolvedLang = language ?? inferLanguageFromPath(fileName)
  const lines = useCodeRows(code, resolvedLang)
  const [attachWindow, visible] = useInlineCodeWindow(lines.length, 20)
  const highlighted = useMemo(
    () => (highlightLines?.length ? new Set(highlightLines) : null),
    [highlightLines],
  )

  return (
    <div
      {...frameStyle}
      data-one-code=""
      data-language={resolvedLang}
      style={{
        backgroundColor: resolvedTheme.background,
        borderColor: resolvedTheme.border,
        ...style,
      }}
    >
      {fileName ? (
        <div
          {...headerStyle}
          style={{
            backgroundColor: resolvedTheme.headerBackground,
            borderBottomColor: resolvedTheme.border,
          }}
        >
          <span {...headerTextStyle} style={{ color: resolvedTheme.lineNumber }}>
            {fileName}
          </span>
        </div>
      ) : null}
      <div
        {...bodyStyle}
        ref={attachWindow}
        style={{ paddingTop: 12 + visible.before, paddingBottom: 12 + visible.after }}
      >
        {lines.slice(visible.first, visible.end).map((tokens, index) => {
          const lineNo = visible.first + index + 1
          return (
            <CodeLineRow
              key={lineNo}
              tokens={tokens}
              lineNo={lineNo}
              highlighted={highlighted?.has(lineNo) ?? false}
              showLineNumbers={showLineNumbers}
              theme={resolvedTheme}
            />
          )
        })}
      </div>
    </div>
  )
})
