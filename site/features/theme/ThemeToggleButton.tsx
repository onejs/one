'use client'

import { style } from 'one'
import { useUserScheme } from './scheme'

const toggleBtn = style({
  display: 'inline-flex',
  alignItems: 'center',
  justifyContent: 'center',
  width: 34,
  height: 34,
  padding: 0,
  color: 'var(--color12)',
  backgroundColor: {
    default: 'transparent',
    hover: 'rgba(0, 0, 0, 0.06)',
    active: 'rgba(0, 0, 0, 0.1)',
  },
  pointerEvents: 'auto',
  borderRadius: 999,
  borderWidth: 0,
  cursor: 'pointer',
  transition: 'background-color 120ms ease',
})

export function ToggleThemeButton() {
  const { onPress, isDark } = useToggleTheme()

  return (
    <button
      type="button"
      {...toggleBtn}
      className={`${toggleBtn.className} theme-toggle-btn`}
      onClick={onPress}
      aria-label={isDark ? 'Switch to light mode' : 'Switch to dark mode'}
      title={isDark ? 'Switch to light mode' : 'Switch to dark mode'}
    >
      {isDark ? (
        <svg
          width="17"
          height="17"
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="1.9"
          strokeLinecap="round"
          strokeLinejoin="round"
          aria-hidden="true"
        >
          <circle cx="12" cy="12" r="4" />
          <path d="M12 2v2" />
          <path d="M12 20v2" />
          <path d="m4.93 4.93 1.41 1.41" />
          <path d="m17.66 17.66 1.41 1.41" />
          <path d="M2 12h2" />
          <path d="M20 12h2" />
          <path d="m6.34 17.66-1.41 1.41" />
          <path d="m19.07 4.93-1.41 1.41" />
        </svg>
      ) : (
        <svg
          width="16"
          height="16"
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="1.9"
          strokeLinecap="round"
          strokeLinejoin="round"
          aria-hidden="true"
        >
          <path d="M12 3a6 6 0 0 0 9 9 9 9 0 1 1-9-9Z" />
        </svg>
      )}
    </button>
  )
}

export function useToggleTheme() {
  const userScheme = useUserScheme()
  const isDark = userScheme.value === 'dark'

  return {
    setting: userScheme.setting,
    scheme: userScheme.value,
    isDark,
    onPress: () => {
      userScheme.set(isDark ? 'light' : 'dark')
    },
  }
}
