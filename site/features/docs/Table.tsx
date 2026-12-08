import React, {
  Children,
  cloneElement,
  isValidElement,
  type HTMLAttributes,
  type ReactNode,
  type TableHTMLAttributes,
  type TdHTMLAttributes,
  type ThHTMLAttributes,
} from 'react'

function extractText(node: ReactNode): string {
  if (typeof node === 'string' || typeof node === 'number') return String(node)
  if (Array.isArray(node)) return node.map(extractText).join('')
  if (isValidElement<{ children?: ReactNode }>(node)) {
    return extractText(node.props.children)
  }
  return ''
}

function collectHeaders(children: ReactNode): string[] {
  const headers: string[] = []
  for (const child of Children.toArray(children)) {
    if (!isValidElement<{ children?: ReactNode }>(child)) continue
    if (child.type === Thead || child.type === 'thead') {
      for (const row of Children.toArray(child.props.children)) {
        if (!isValidElement<{ children?: ReactNode }>(row)) continue
        for (const cell of Children.toArray(row.props.children)) {
          if (!isValidElement<{ children?: ReactNode }>(cell)) continue
          headers.push(extractText(cell.props.children).trim())
        }
        break
      }
    }
  }
  return headers
}

function annotateBody(children: ReactNode, headers: string[]): ReactNode {
  if (!headers.length) return children
  return Children.map(children, (child) => {
    if (!isValidElement<{ children?: ReactNode }>(child)) return child
    if (child.type !== Tbody && child.type !== 'tbody') return child
    const rows = Children.map(child.props.children, (row) => {
      if (!isValidElement<{ children?: ReactNode }>(row)) return row
      let col = 0
      const cells = Children.map(row.props.children, (cell) => {
        if (!isValidElement<{ 'data-label'?: string; children?: ReactNode }>(cell)) return cell
        const index = col++
        const label = headers[index]
        if (!label) return cell
        const nextProps = cell.props['data-label'] ? {} : { 'data-label': label }
        // keep inline text and <code> children in one inline run when mobile flex-stacks cells
        if (index > 0) {
          return cloneElement(
            cell,
            nextProps,
            <span className="docs-td-val">{cell.props.children}</span>,
          )
        }
        return cloneElement(cell, nextProps)
      })
      return cloneElement(row, {}, cells)
    })
    return cloneElement(child, {}, rows)
  })
}

export const Table = ({
  className,
  children,
  ...props
}: TableHTMLAttributes<HTMLTableElement>) => {
  const headers = collectHeaders(children)
  return (
    <div className="docs-table-wrap">
      <table
        {...props}
        className={['docs-table', 'mdx-table', className].filter(Boolean).join(' ')}
      >
        {annotateBody(children, headers)}
      </table>
    </div>
  )
}

export const Thead = (props: HTMLAttributes<HTMLTableSectionElement>) => (
  <thead {...props} />
)

export const Tbody = (props: HTMLAttributes<HTMLTableSectionElement>) => (
  <tbody {...props} />
)

export const Tr = (props: HTMLAttributes<HTMLTableRowElement>) => <tr {...props} />

export const Th = ({ className, ...props }: ThHTMLAttributes<HTMLTableCellElement>) => (
  <th {...props} className={className ? `docs-th ${className}` : 'docs-th'} />
)

export const Td = ({ className, ...props }: TdHTMLAttributes<HTMLTableCellElement>) => (
  <td {...props} className={className ? `docs-td ${className}` : 'docs-td'} />
)
