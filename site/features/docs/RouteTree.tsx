import { File, Folder, Minus, Plus } from '~/components/icons'

type RouteNode = {
  name: string
  description?: string
  highlight?: boolean
  children?: RouteNode[]
  delete?: boolean
  add?: boolean
}

export const RouteTree = ({
  routes,
  indent = 0,
}: {
  routes: RouteNode[]
  indent?: number
}) => {
  return (
    <div className={indent ? 'docs-route-tree-nested' : 'docs-route-tree'}>
      <div style={{ overflowX: 'auto', width: '100%' }}>
        <div style={{ display: 'flex', flexDirection: 'column', minWidth: '100%' }}>
          {routes.map((route, i) => {
            const Icon = route.children ? Folder : File
            const StatusIcon = route.delete ? Minus : route.add ? Plus : null
            const statusColor = route.delete
              ? 'var(--red10)'
              : route.add
                ? 'var(--green10)'
                : undefined

            return (
              <div
                data-component="RouteTree"
                key={i}
                style={{
                  borderBottom: '1px solid var(--color3)',
                  backgroundColor:
                    route.highlight || route.add ? 'var(--color2)' : undefined,
                  marginBottom: i === routes.length - 1 ? -1 : undefined,
                }}
              >
                <div className="docs-route-tree-row">
                  <div
                    className="docs-route-tree-name-cell"
                    style={indent ? { paddingLeft: 39 } : undefined}
                  >
                    <Icon
                      size={12}
                      color="var(--color10)"
                      style={!route.children ? { opacity: 0.5, flexShrink: 0 } : { flexShrink: 0 }}
                    />
                    {StatusIcon && (
                      <StatusIcon size={12} color={statusColor} style={{ flexShrink: 0 }} />
                    )}
                    <p className="docs-route-tree-name">{route.name}</p>
                  </div>
                  <div className="docs-route-tree-desc-cell">
                    <p className="docs-route-tree-desc">{route.description}</p>
                  </div>
                </div>

                {route.children && (
                  <div>
                    <RouteTree routes={route.children} indent={indent + 1} />
                  </div>
                )}
              </div>
            )
          })}
        </div>
      </div>
    </div>
  )
}
