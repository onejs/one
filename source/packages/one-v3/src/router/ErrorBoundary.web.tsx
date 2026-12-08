import { useEffect, type CSSProperties } from 'react'
import type { ErrorBoundaryProps } from './routeModules'

const shell: CSSProperties = {
  minHeight: '100vh',
  display: 'grid',
  placeItems: 'center',
  padding: 24,
  backgroundColor: '#0a0a0f',
  color: '#e8e8e8',
  fontFamily: 'system-ui, sans-serif',
}
const panel: CSSProperties = {
  width: '100%',
  maxWidth: 600,
  padding: 20,
  borderRadius: 12,
  backgroundColor: '#1a1a2e',
}
const diagnostic: CSSProperties = {
  padding: 12,
  borderRadius: 8,
  backgroundColor: '#16162a',
  whiteSpace: 'pre-wrap',
  overflowWrap: 'anywhere',
}
const button: CSSProperties = {
  display: 'inline-block',
  marginRight: 12,
  padding: '12px 20px',
  border: 0,
  borderRadius: 8,
  backgroundColor: '#3b82f6',
  color: '#fff',
  cursor: 'pointer',
}

export function ErrorBoundary({ error, retry, route }: ErrorBoundaryProps) {
  const development = process.env.NODE_ENV === 'development'
  useEffect(() => {
    globalThis.window?.dispatchEvent(
      new CustomEvent('one-error', {
        detail: {
          error: { name: error.name, message: error.message, stack: error.stack },
          route: route ?? {},
          timestamp: Date.now(),
          type: route?.errorType ?? 'render',
        },
      }),
    )
  }, [error, route])
  return (
    <main style={shell}>
      <section role="alert" style={panel}>
        <h1>Something went wrong</h1>
        {route?.pathname && <p>on {route.pathname}</p>}
        <p style={diagnostic}>{error.message || 'An unexpected error occurred'}</p>
        {development && error.stack && (
          <details>
            <summary>Stack trace</summary>
            <pre style={diagnostic}>{error.stack}</pre>
          </details>
        )}
        {development && route && (
          <details>
            <summary>Route info</summary>
            <pre style={diagnostic}>{JSON.stringify(route, null, 2)}</pre>
          </details>
        )}
        <p>
          <button type="button" style={button} onClick={() => void retry()}>
            Try Again
          </button>
          <a href="/" style={button}>
            Go Home
          </a>
        </p>
      </section>
    </main>
  )
}
