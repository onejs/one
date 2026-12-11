import { Badge, type BadgeVariant } from '../features/docs/Badge'

const badgeStatuses = {
  experimental: {
    theme: 'red',
    text: 'Experimental',
  },
  stable: {
    theme: 'green',
    text: 'Stable',
  },
  'mostly-stable': {
    theme: 'blue',
    text: 'Mostly Stable',
  },
  developing: {
    theme: 'purple',
    text: 'Developing',
  },
  early: {
    theme: 'orange',
    text: 'Early',
  },
} as const satisfies Record<string, { theme: BadgeVariant; text: string }>

export const Status = ({
  is,
  text,
}: {
  is: keyof typeof badgeStatuses
  /** Overrides the badge text */
  text?: string
}) => {
  const info = badgeStatuses[is] ?? badgeStatuses.developing
  return (
    <Badge
      variant={info.theme}
      style={{
        display: 'inline-flex',
        whiteSpace: 'nowrap',
        fontFamily: 'var(--font-mono)',
        letterSpacing: -0.5,
        transform: 'translateY(-2px)',
        marginInline: 6,
      }}
    >
      {text || info.text}
    </Badge>
  )
}
