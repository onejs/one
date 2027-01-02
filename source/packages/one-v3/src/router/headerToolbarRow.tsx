import { ToolbarMenu } from './toolbarMenu'
import type { ScreenEntry } from './Stack'
import type { HeaderItem } from './uikitStackTypes'

// for hosts without a native bar: Linux, Windows and Android's split columns.
// the web is headless
export const drawsToolbar = process.env.ONE_PLATFORM !== 'web'

export function HeaderToolbarRow({
  screen,
  canGoBack = false,
}: {
  screen: ScreenEntry
  canGoBack?: boolean
}) {
  const { options } = screen
  if (options.headerShown === false) return null
  const context = { canGoBack, tintColor: options.headerTintColor ?? 'currentColor' }
  const items = [
    ...(options.unstable_headerLeftItems?.(context) ?? []),
    ...(options.unstable_headerRightItems?.(context) ?? []),
  ].filter(
    (item): item is Extract<HeaderItem, { type: 'picker' | 'button' | 'menu' }> =>
      item.type === 'picker' ||
      item.type === 'button' ||
      (process.env.ONE_PLATFORM === 'linux' && item.type === 'menu'),
  )
  if (!items.length) return null
  return (
    <div
      style={{
        display: 'flex',
        justifyContent: 'flex-end',
        flexShrink: 0,
        gap: 8,
        padding: 8,
      }}
    >
      {items.map((item, group) =>
        item.type === 'menu' ? (
          <ToolbarMenu key={group + '-' + item.identifier} item={item} />
        ) : item.type === 'button' ? (
          <button
            key={group + '-' + item.label}
            type="button"
            aria-label={item['aria-label']}
            data-testid={item.identifier}
            disabled={item.disabled}
            onClick={item.onClick}
            style={{
              font: 'inherit',
              padding: '4px 12px',
              color: typeof item.tintColor === 'string' ? item.tintColor : 'inherit',
              border: 0,
              borderRadius: 8,
              backgroundColor: 'color-mix(in srgb, CanvasText 12%, Canvas)',
            }}
          >
            {item.label}
          </button>
        ) : (
          <div
            key={group + '-' + item.identifier}
            role="group"
            style={{
              display: 'inline-flex',
              borderRadius: 8,
              padding: 2,
              backgroundColor: 'color-mix(in srgb, CanvasText 12%, Canvas)',
            }}
          >
            {item.items.map(({ label, disabled, onClick }, index) => (
              <button
                key={index + '-' + label}
                type="button"
                aria-pressed={index === item.selectedIndex}
                disabled={disabled}
                onClick={onClick}
                style={{
                  font: 'inherit',
                  padding: '4px 12px',
                  color: 'inherit',
                  border: 0,
                  borderRadius: 6,
                  backgroundColor:
                    index === item.selectedIndex ? 'Canvas' : 'transparent',
                }}
              >
                {label}
              </button>
            ))}
          </div>
        ),
      )}
    </div>
  )
}
