import React, { type ReactNode } from 'react'

export function unwrapText(children: ReactNode): ReactNode {
  return React.Children.toArray(children).flatMap((x) => {
    if (React.isValidElement<{ className?: string; children?: ReactNode }>(x)) {
      if (x.props.className === 'docs-code-frame') return [x]
      if (
        x.type === 'p' ||
        x.type === React.Fragment ||
        (typeof x.type === 'function' &&
          (x.type as { isDocsParagraph?: boolean }).isDocsParagraph)
      ) {
        return unwrapText(x.props.children)
      }
    }
    return [x]
  })
}
