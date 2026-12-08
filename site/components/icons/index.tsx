import type { SVGProps } from 'react'

export type IconProps = Omit<SVGProps<SVGSVGElement>, 'color'> & {
  size?: number | string
  color?: string
}

const SIZE_MAP: Record<string, number> = {
  '1': 16,
  '2': 20,
  '3': 24,
  '4': 28,
}

function resolveSize(size: number | string | undefined, fallback = 24): number | string {
  if (size === undefined) return fallback
  if (typeof size === 'number') return size
  return SIZE_MAP[size] ?? size
}

function resolveColor(color: string | undefined): string {
  if (!color) return 'currentColor'
  if (color.startsWith('var(') || color.startsWith('#') || color.startsWith('rgb') || color.startsWith('hsl') || color === 'currentColor' || color === 'none') {
    return color
  }
  return `var(--${color}, ${color})`
}

function makeIcon(children: (stroke: string) => React.ReactNode) {
  return function Icon({
    size = 24,
    color,
    width,
    height,
    strokeWidth = 2,
    ...rest
  }: IconProps) {
    const resolvedSize = resolveSize(size)
    const stroke = resolveColor(color)
    return (
      <svg
        width={width ?? resolvedSize}
        height={height ?? resolvedSize}
        viewBox="0 0 24 24"
        fill="none"
        stroke={stroke}
        strokeWidth={strokeWidth}
        strokeLinecap="round"
        strokeLinejoin="round"
        {...rest}
      >
        {children(stroke)}
      </svg>
    )
  }
}

export const ChevronDown = makeIcon((s) => <path d="m6 9 6 6 6-6" stroke={s} />)
export const ChevronLeft = makeIcon((s) => <path d="m15 18-6-6 6-6" stroke={s} />)
export const ChevronRight = makeIcon((s) => <path d="m9 18 6-6-6-6" stroke={s} />)
export const ChevronUp = makeIcon((s) => <path d="m18 15-6-6-6 6" stroke={s} />)

export const Database = makeIcon((s) => (
  <>
    <ellipse cx="12" cy="5" rx="9" ry="3" stroke={s} />
    <path d="M3 5V19A9 3 0 0 0 21 19V5" stroke={s} />
    <path d="M3 12A9 3 0 0 0 21 12" stroke={s} />
  </>
))

export const File = makeIcon((s) => (
  <>
    <path
      d="M6 22a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h8a2.4 2.4 0 0 1 1.704.706l3.588 3.588A2.4 2.4 0 0 1 20 8v12a2 2 0 0 1-2 2z"
      stroke={s}
    />
    <path d="M14 2v5a1 1 0 0 0 1 1h5" stroke={s} />
  </>
))

export const FileStack = makeIcon((s) => (
  <>
    <path d="M11 21a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1v-8a1 1 0 0 1 1-1" stroke={s} />
    <path d="M16 16a1 1 0 0 1-1 1H9a1 1 0 0 1-1-1V8a1 1 0 0 1 1-1" stroke={s} />
    <path
      d="M21 6a2 2 0 0 0-.586-1.414l-2-2A2 2 0 0 0 17 2h-3a1 1 0 0 0-1 1v8a1 1 0 0 0 1 1h6a1 1 0 0 0 1-1z"
      stroke={s}
    />
  </>
))

export const Folder = makeIcon((s) => (
  <path
    d="M20 20a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-7.9a2 2 0 0 1-1.69-.9L9.6 3.9A2 2 0 0 0 7.93 3H4a2 2 0 0 0-2 2v13a2 2 0 0 0 2 2Z"
    stroke={s}
  />
))

export const FolderCheck = makeIcon((s) => (
  <>
    <path
      d="M20 20a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-7.9a2 2 0 0 1-1.69-.9L9.6 3.9A2 2 0 0 0 7.93 3H4a2 2 0 0 0-2 2v13a2 2 0 0 0 2 2Z"
      stroke={s}
    />
    <path d="m9 13 2 2 4-4" stroke={s} />
  </>
))

export const Link2 = makeIcon((s) => (
  <>
    <path d="M9 17H7A5 5 0 0 1 7 7h2" stroke={s} />
    <path d="M15 7h2a5 5 0 1 1 0 10h-2" stroke={s} />
    <line x1="8" x2="16" y1="12" y2="12" stroke={s} />
  </>
))

export const Loader = makeIcon((s) => (
  <>
    <path d="M12 2v4" stroke={s} />
    <path d="m16.2 7.8 2.9-2.9" stroke={s} />
    <path d="M18 12h4" stroke={s} />
    <path d="m16.2 16.2 2.9 2.9" stroke={s} />
    <path d="M12 18v4" stroke={s} />
    <path d="m4.9 19.1 2.9-2.9" stroke={s} />
    <path d="M2 12h4" stroke={s} />
    <path d="m4.9 4.9 2.9 2.9" stroke={s} />
  </>
))

export const Menu = makeIcon((s) => (
  <>
    <path d="M4 5h16" stroke={s} />
    <path d="M4 12h16" stroke={s} />
    <path d="M4 19h16" stroke={s} />
  </>
))

export const Minus = makeIcon((s) => <path d="M5 12h14" stroke={s} />)

export const Moon = makeIcon((s) => (
  <path
    d="M20.985 12.486a9 9 0 1 1-9.473-9.472c.405-.022.617.46.402.803a6 6 0 0 0 8.268 8.268c.344-.215.825-.004.803.401"
    stroke={s}
  />
))

export const Plus = makeIcon((s) => (
  <>
    <path d="M5 12h14" stroke={s} />
    <path d="M12 5v14" stroke={s} />
  </>
))

export const Search = makeIcon((s) => (
  <>
    <path d="m21 21-4.34-4.34" stroke={s} />
    <circle cx="11" cy="11" r="8" stroke={s} />
  </>
))

export const Sun = makeIcon((s) => (
  <>
    <circle cx="12" cy="12" r="4" stroke={s} />
    <path d="M12 2v2" stroke={s} />
    <path d="M12 20v2" stroke={s} />
    <path d="m4.93 4.93 1.41 1.41" stroke={s} />
    <path d="m17.66 17.66 1.41 1.41" stroke={s} />
    <path d="M2 12h2" stroke={s} />
    <path d="M20 12h2" stroke={s} />
    <path d="m6.34 17.66-1.41 1.41" stroke={s} />
    <path d="m19.07 4.93-1.41 1.41" stroke={s} />
  </>
))

export const SunMoon = makeIcon((s) => (
  <>
    <path d="M12 2v2" stroke={s} />
    <path
      d="M14.837 16.385a6 6 0 1 1-7.223-7.222c.624-.147.97.66.715 1.248a4 4 0 0 0 5.26 5.259c.589-.255 1.396.09 1.248.715"
      stroke={s}
    />
    <path d="M16 12a4 4 0 0 0-4-4" stroke={s} />
    <path d="m19 5-1.256 1.256" stroke={s} />
    <path d="M20 12h2" stroke={s} />
  </>
))

export const TabletSmartphone = makeIcon((s) => (
  <>
    <rect width="10" height="14" x="3" y="8" rx="2" stroke={s} />
    <path d="M5 4a2 2 0 0 1 2-2h12a2 2 0 0 1 2 2v16a2 2 0 0 1-2 2h-2.4" stroke={s} />
    <path d="M8 18h.01" stroke={s} />
  </>
))

export const Triangle = makeIcon((s) => (
  <path
    d="M13.73 4a2 2 0 0 0-3.46 0l-8 14A2 2 0 0 0 4 21h16a2 2 0 0 0 1.73-3Z"
    stroke={s}
  />
))

export const X = makeIcon((s) => (
  <>
    <path d="M18 6 6 18" stroke={s} />
    <path d="m6 6 12 12" stroke={s} />
  </>
))
