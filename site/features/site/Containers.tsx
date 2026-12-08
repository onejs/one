import { style } from 'one'
import type { CSSProperties, ReactNode } from 'react'

const containerDocsStyle = style({
  display: 'flex',
  flexDirection: 'column',
  position: 'relative',
  width: '100%',
  marginInline: 'auto',
  paddingTop: { default: 32, gtSm: 40 },
  paddingBottom: 64,
  paddingLeft: { default: 20, gtSm: 44 },
  paddingRight: { default: 20, gtSm: 44, gtLg: 56 },
  maxWidth: {
    default: 880,
    gtSm: 760,
    gtMd: 'calc(100vw - 440px)',
    gtLg: 820,
  },
  marginLeft: { gtMd: 240, gtLg: 'auto' },
  marginRight: { gtMd: 0, gtLg: 'auto' },
})

const containerSmStyle = style({
  display: 'flex',
  flexDirection: 'column',
  position: 'relative',
  width: '100%',
  maxWidth: 900,
  marginInline: 'auto',
  paddingInline: { default: 24, gtSm: 60 },
  paddingBlock: { default: 13, gtSm: 32 },
  borderRadius: 34,
})

const containerStyle = style({
  display: 'flex',
  flexDirection: 'column',
  position: 'relative',
  width: '100%',
  marginInline: 'auto',
  paddingLeft: 18,
  paddingRight: { default: 18, gtSm: 7, gtMd: 7, gtLg: 60 },
  maxWidth: { gtSm: 760, gtMd: 760, gtLg: 840 },
})

export function ContainerDocs({
  children,
  className,
  style: inlineStyle,
}: {
  children?: ReactNode
  className?: string
  style?: CSSProperties
}) {
  return (
    <div
      className={className ? `${containerDocsStyle.className} ${className}` : containerDocsStyle.className}
      style={inlineStyle}
    >
      {children}
    </div>
  )
}

export function ContainerSm({
  children,
  maxWidth,
  className,
  style: inlineStyle,
}: {
  children?: ReactNode
  maxWidth?: number | string
  className?: string
  style?: CSSProperties
}) {
  return (
    <div
      className={className ? `${containerSmStyle.className} ${className}` : containerSmStyle.className}
      style={maxWidth !== undefined ? { maxWidth, ...inlineStyle } : inlineStyle}
    >
      {children}
    </div>
  )
}

export function Container({
  children,
  className,
  style: inlineStyle,
}: {
  children?: ReactNode
  className?: string
  style?: CSSProperties
}) {
  return (
    <div
      className={className ? `${containerStyle.className} ${className}` : containerStyle.className}
      style={inlineStyle}
    >
      {children}
    </div>
  )
}
