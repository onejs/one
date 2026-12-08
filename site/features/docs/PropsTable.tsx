import { CodeInline } from './Code'
import { Table, Tbody, Td, Th, Thead, Tr } from './Table'

export type PropDef = {
  name: string
  required?: boolean
  deprecated?: boolean
  default?: string | boolean
  type: string
  description?: string
}

const typeText = (row: PropDef) =>
  row.default === undefined ? row.type : `${row.type} = ${String(row.default)}`

export function PropsTable({
  title = 'Props',
  data,
}: {
  title?: string
  data: PropDef[]
  source?: string
}) {
  return (
    <Table aria-label={title} className="docs-props-table">
      <Thead>
        <Tr>
          <Th>{title}</Th>
          <Th className="docs-props-hide-sm">Type</Th>
          <Th className="docs-props-hide-sm">Description</Th>
        </Tr>
      </Thead>
      <Tbody>
        {data.map((row) => (
          <Tr key={row.name}>
            <Td style={{ verticalAlign: 'baseline' }}>
              <div className="docs-props-name-col">
                <CodeInline
                  style={{
                    whiteSpace: 'nowrap',
                    textDecoration: row.deprecated ? 'line-through' : 'none',
                  }}
                >
                  {row.name}
                  {row.required ? ' (required)' : ''}
                </CodeInline>
                <span className="docs-props-type-mobile">{typeText(row)}</span>
                {row.description && (
                  <span className="docs-props-desc-mobile">{row.description}</span>
                )}
              </div>
            </Td>
            <Td className="docs-props-hide-sm docs-props-type-desktop">
              {typeText(row)}
            </Td>
            <Td className="docs-props-hide-sm" style={{ verticalAlign: 'baseline' }}>
              {row.description}
            </Td>
          </Tr>
        ))}
      </Tbody>
    </Table>
  )
}
