import { Link as OneLink, style, type Href, type LinkProps as OneLinkProps } from 'one'

export type LinkProps = OneLinkProps<Href>

const linkStyle = style({
  fontFamily: 'inherit',
  cursor: 'pointer',
  color: { default: 'inherit', hover: 'var(--color12)' },
  fontSize: 'inherit',
  lineHeight: 'inherit',
  textDecorationColor: { default: 'var(--color04)', hover: 'var(--color12)' },
})

export const Link = ({ className, ...props }: LinkProps) => {
  const combined = [linkStyle.className, 't_Link', className].filter(Boolean).join(' ')
  return <OneLink {...props} className={combined} />
}
