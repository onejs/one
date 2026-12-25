import { memo, useCallback, useMemo, type ReactNode } from 'react'
import { inferLanguageFromPath, resolveCodeTheme } from '../code/themes'
import { style as oneStyle } from '../style'
import { useCodeDark, useCodeWideViewport } from './codeEnv'
import { useDiffRows } from './useCodeRows'
import { useInlineCodeWindow } from './useInlineCodeWindow'
import { VirtualList } from './VirtualList'
import type { CodeTheme, CodeThemeMode, DiffFile, DiffLine } from '../code/types'
import type { CSSProperties } from '../jsx'
import type { DiffCell, SplitRow, StackedRow } from './codeRows'

export type DiffLayout = 'auto' | 'split' | 'stacked'

export type DiffProps = {
  oldFile?: DiffFile
  newFile?: DiffFile
  patch?: string
  language?: string
  layout?: DiffLayout
  theme?: CodeThemeMode
  showLineNumbers?: boolean
  context?: number
  renderAnnotation?: (line: DiffLine) => ReactNode
  maxHeight?: number
  style?: CSSProperties
}

const VIRTUALIZE_THRESHOLD = 200
const SPLIT_BREAKPOINT = 860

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

const hunkStyle = oneStyle({
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'center',
  paddingTop: 4,
  paddingBottom: 4,
  paddingLeft: 12,
  paddingRight: 12,
})

const hunkTextStyle = oneStyle({
  fontFamily: 'ui-monospace, Menlo, Consolas, monospace',
  fontSize: 11,
  lineHeight: '18px',
  whiteSpace: 'pre',
  minWidth: 0,
  overflow: 'hidden',
  textOverflow: 'ellipsis',
})

const rowStyle = oneStyle({
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'stretch',
  minHeight: 19,
})

const splitRowStyle = oneStyle({
  display: 'flex',
  flexDirection: 'row',
  alignItems: 'stretch',
  width: '100%',
  minHeight: 19,
})

const splitCellStyle = oneStyle({
  display: 'flex',
  flexDirection: 'row',
  flex: 1,
  minWidth: 0,
  overflow: 'hidden',
  paddingRight: 8,
  ...(process.env.ONE_PLATFORM === 'web' || !process.env.ONE_PLATFORM
    ? { overflowX: 'auto' }
    : null),
})

const gutterStyle = oneStyle({
  fontFamily: 'ui-monospace, Menlo, Consolas, monospace',
  fontSize: 11,
  lineHeight: '19px',
  boxSizing: 'border-box',
  width: 44,
  minWidth: 44,
  paddingLeft: 6,
  paddingRight: 6,
  textAlign: 'right',
  whiteSpace: 'nowrap',
  userSelect: 'none',
  flexShrink: 0,
})

const signStyle = oneStyle({
  fontFamily: 'ui-monospace, Menlo, Consolas, monospace',
  fontSize: 12,
  lineHeight: '19px',
  width: 14,
  textAlign: 'center',
  whiteSpace: 'nowrap',
  userSelect: 'none',
  flexShrink: 0,
})

const codeTextStyle = oneStyle({
  fontFamily: 'ui-monospace, Menlo, Consolas, monospace',
  fontSize: 12,
  lineHeight: '19px',
  minWidth: 0,
  whiteSpace: 'pre-wrap',
  overflowWrap: 'anywhere',
  paddingRight: 12,
  flex: 1,
})

const emptyStyle = oneStyle({
  padding: 16,
  fontSize: 13,
})

function renderHighlightedLine(row: DiffCell, theme: CodeTheme): ReactNode {
  const { line, tokens } = row
  if (!line.content) return ' '
  const highlightBg =
    line.type === 'add' ? theme.insertedHighlight : theme.deletedHighlight
  return tokens.map((token, index) => {
    const color = token.scope === 'plain' ? undefined : theme.scopes[token.scope]
    const backgroundColor = token.changed ? highlightBg : undefined
    if (!color && !backgroundColor) return token.text
    return (
      <span
        key={index}
        style={{ color, backgroundColor, borderRadius: backgroundColor ? 2 : undefined }}
      >
        {token.text}
      </span>
    )
  })
}

const StackedDiffRow = memo(function StackedDiffRow({
  row,
  render,
}: {
  row: StackedRow
  render: (row: StackedRow) => ReactNode
}) {
  return render(row)
})

const SplitDiffRow = memo(function SplitDiffRow({
  row,
  render,
}: {
  row: SplitRow
  render: (row: SplitRow) => ReactNode
}) {
  return render(row)
})

export const Diff = memo(function Diff({
  oldFile,
  newFile,
  patch,
  language,
  layout = 'auto',
  theme = 'auto',
  showLineNumbers = true,
  context = 3,
  renderAnnotation,
  maxHeight,
  style,
}: DiffProps) {
  const dark = useCodeDark()
  const wideViewport = useCodeWideViewport(SPLIT_BREAKPOINT, layout === 'auto')
  const resolvedTheme = useMemo(() => resolveCodeTheme(theme, dark), [theme, dark])
  const filePath = newFile?.path ?? oldFile?.path
  const resolvedLang =
    language ?? newFile?.language ?? oldFile?.language ?? inferLanguageFromPath(filePath)
  const resolvedLayout: 'split' | 'stacked' =
    layout === 'auto' ? (wideViewport ? 'split' : 'stacked') : layout

  const rows = useDiffRows(
    patch,
    oldFile?.content ?? '',
    newFile?.content ?? '',
    context,
    resolvedLang,
    resolvedLayout,
  )
  const stackedRows = rows?.stacked ?? []
  const splitRows = rows?.split ?? []

  const renderStackedRow = useCallback(
    (row: StackedRow) => {
      if (row.kind === 'hunk') {
        return (
          <div
            key={row.key}
            {...hunkStyle}
            style={{ backgroundColor: resolvedTheme.headerBackground }}
          >
            <span {...hunkTextStyle} style={{ color: resolvedTheme.scopes.attribute }}>
              {row.header}
            </span>
          </div>
        )
      }
      const { line } = row
      const bg =
        line.type === 'add'
          ? resolvedTheme.insertedBackground
          : line.type === 'delete'
            ? resolvedTheme.deletedBackground
            : undefined
      const sign = line.type === 'add' ? '+' : line.type === 'delete' ? '-' : ' '
      const signColor =
        line.type === 'add'
          ? resolvedTheme.scopes.inserted
          : line.type === 'delete'
            ? resolvedTheme.scopes.deleted
            : resolvedTheme.lineNumber
      const annotation = renderAnnotation?.(line)

      return (
        <div key={row.key}>
          <div {...rowStyle} style={bg ? { backgroundColor: bg } : undefined}>
            {showLineNumbers ? (
              <>
                <span {...gutterStyle} style={{ color: resolvedTheme.lineNumber }}>
                  {line.oldLine ?? ''}
                </span>
                <span {...gutterStyle} style={{ color: resolvedTheme.lineNumber }}>
                  {line.newLine ?? ''}
                </span>
              </>
            ) : null}
            <span {...signStyle} style={{ color: signColor }}>
              {sign}
            </span>
            <span {...codeTextStyle} style={{ color: resolvedTheme.foreground }}>
              {renderHighlightedLine(row, resolvedTheme)}
            </span>
          </div>
          {annotation}
        </div>
      )
    },
    [renderAnnotation, resolvedTheme, showLineNumbers],
  )

  const renderSplitRow = useCallback(
    (row: SplitRow) => {
      if (row.kind === 'hunk') {
        return (
          <div
            key={row.key}
            {...hunkStyle}
            style={{ backgroundColor: resolvedTheme.headerBackground }}
          >
            <span {...hunkTextStyle} style={{ color: resolvedTheme.scopes.attribute }}>
              {row.header}
            </span>
          </div>
        )
      }
      const renderSide = (side: DiffCell | undefined, isRight: boolean) => {
        if (!side) {
          return (
            <div
              {...splitCellStyle}
              style={{
                backgroundColor: resolvedTheme.headerBackground,
                borderLeftWidth: isRight ? 1 : 0,
                borderLeftStyle: isRight ? 'solid' : undefined,
                borderLeftColor: isRight ? resolvedTheme.border : undefined,
              }}
            />
          )
        }
        const { line } = side
        const bg =
          line.type === 'add'
            ? resolvedTheme.insertedBackground
            : line.type === 'delete'
              ? resolvedTheme.deletedBackground
              : undefined
        const sign = line.type === 'add' ? '+' : line.type === 'delete' ? '-' : ' '
        const signColor =
          line.type === 'add'
            ? resolvedTheme.scopes.inserted
            : line.type === 'delete'
              ? resolvedTheme.scopes.deleted
              : resolvedTheme.lineNumber
        return (
          <div
            {...splitCellStyle}
            style={{
              backgroundColor: bg,
              borderLeftWidth: isRight ? 1 : 0,
              borderLeftStyle: isRight ? 'solid' : undefined,
              borderLeftColor: isRight ? resolvedTheme.border : undefined,
            }}
          >
            {showLineNumbers ? (
              <span {...gutterStyle} style={{ color: resolvedTheme.lineNumber }}>
                {(isRight ? line.newLine : line.oldLine) ?? ''}
              </span>
            ) : null}
            <span {...signStyle} style={{ color: signColor }}>
              {sign}
            </span>
            <span {...codeTextStyle} style={{ color: resolvedTheme.foreground }}>
              {renderHighlightedLine(side, resolvedTheme)}
            </span>
          </div>
        )
      }
      const annotation =
        (row.right && renderAnnotation?.(row.right.line)) ??
        (row.left && row.left.line.type === 'delete'
          ? renderAnnotation?.(row.left.line)
          : null)

      return (
        <div key={row.key}>
          <div {...splitRowStyle}>
            {renderSide(row.left, false)}
            {renderSide(row.right, true)}
          </div>
          {annotation}
        </div>
      )
    },
    [renderAnnotation, resolvedTheme, showLineNumbers],
  )

  const rowCount = resolvedLayout === 'split' ? splitRows.length : stackedRows.length
  const [attachWindow, visible] = useInlineCodeWindow(
    rowCount,
    rowCount > VIRTUALIZE_THRESHOLD || renderAnnotation ? null : (rows?.offsets ?? null),
  )
  const viewportStyle: CSSProperties = {
    flexGrow: 0,
    flexShrink: 0,
    flexBasis: 'auto',
    height: maxHeight ?? 520,
  }

  return (
    <div
      {...frameStyle}
      data-one-diff=""
      data-layout={resolvedLayout}
      style={{
        backgroundColor: resolvedTheme.background,
        borderColor: resolvedTheme.border,
        ...style,
      }}
    >
      {filePath ? (
        <div
          {...headerStyle}
          style={{
            backgroundColor: resolvedTheme.headerBackground,
            borderBottomColor: resolvedTheme.border,
          }}
        >
          <span {...headerTextStyle} style={{ color: resolvedTheme.foreground }}>
            {filePath}
          </span>
        </div>
      ) : null}
      {!rows ? null : rowCount === 0 ? (
        <div {...emptyStyle} style={{ color: resolvedTheme.lineNumber }}>
          No changes
        </div>
      ) : rowCount > VIRTUALIZE_THRESHOLD ? (
        resolvedLayout === 'split' ? (
          <VirtualList
            items={splitRows}
            itemKey={(row) => row.key}
            estimatedRowHeight={22}
            renderItem={renderSplitRow}
            style={viewportStyle}
          />
        ) : (
          <VirtualList
            items={stackedRows}
            itemKey={(row) => row.key}
            estimatedRowHeight={22}
            renderItem={renderStackedRow}
            style={viewportStyle}
          />
        )
      ) : (
        <div
          style={maxHeight === undefined ? undefined : { overflowY: 'auto', maxHeight }}
        >
          {resolvedLayout === 'split' ? (
            <div
              ref={attachWindow}
              style={{ paddingTop: visible.before, paddingBottom: visible.after }}
            >
              {splitRows.slice(visible.first, visible.end).map((row) => (
                <SplitDiffRow key={row.key} row={row} render={renderSplitRow} />
              ))}
            </div>
          ) : (
            <div
              ref={attachWindow}
              style={{
                paddingTop: visible.before,
                paddingBottom: visible.after,
              }}
            >
              {stackedRows.slice(visible.first, visible.end).map((row) => (
                <StackedDiffRow key={row.key} row={row} render={renderStackedRow} />
              ))}
            </div>
          )}
        </div>
      )}
    </div>
  )
})
