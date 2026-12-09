import './app.css'
import './fonts.css'

import { type ErrorBoundaryProps, Slot, usePathname } from 'one'
import { CONSOLE_SQUARE_INLINE_CSS } from '~/features/brand/displayFont'
import { CopyEdit } from '~/features/copyEdit/CopyEdit'
import { SITE_CONFIG } from '~/features/siteConfig'
import {
  MetaTheme,
  SCHEME_BOOTSTRAP_SCRIPT,
  SchemeProvider,
} from '~/features/theme/scheme'
import { ContainerSm } from '../features/site/Containers'
import { Footer } from '../features/site/Footer'

// a page that fails to load (usually a chunk removed by a newer deploy) gets a
// reload button instead of an empty document
export function ErrorBoundary({ error }: ErrorBoundaryProps) {
  return (
    <main style={{ maxWidth: 520, margin: '80px auto', padding: '0 24px' }}>
      <h2 style={{ margin: '0 0 8px' }}>This page didn't load</h2>
      <p style={{ margin: '0 0 20px', color: 'var(--color11)' }}>{error.message}</p>
      <button type="button" onClick={() => window.location.reload()}>
        Reload
      </button>
    </main>
  )
}

export default function Layout() {
  // the home page keeps the yellow hero chrome in both schemes so safari iOS
  // does not snap the safe area to black on scroll
  const isHome = usePathname() === '/'
  const heroTop = isHome

  return (
    <html lang="en-US" data-hero-top={heroTop ? '' : undefined} suppressHydrationWarning>
      <head>
        <meta charSet="utf-8" />
        <meta name="color-scheme" content="light dark" />
        <script
          suppressHydrationWarning
          dangerouslySetInnerHTML={{ __html: SCHEME_BOOTSTRAP_SCRIPT }}
        />
        <meta httpEquiv="X-UA-Compatible" content="IE=edge" />
        <meta property="twitter:card" content="summary_large_image" />
        <meta
          name="viewport"
          content="width=device-width, initial-scale=1, maximum-scale=5"
        />
        <MetaTheme heroTop={heroTop} />
        <style dangerouslySetInnerHTML={{ __html: CONSOLE_SQUARE_INLINE_CSS }} />
        <link rel="icon" type="image/svg+xml" href="/favicon.svg" />
        <link rel="icon" href="/favicon.png" sizes="32x32" />
        <link rel="icon" href="/large-icon.png" sizes="192x192" />
        {isHome ? (
          <>
            <link
              rel="preload"
              as="image"
              href="/hero/mac.webp"
              imageSrcSet="/hero/mac-sm.webp 640w, /hero/mac.webp 1100w"
              imageSizes="(max-width: 800px) 76vw, 470px"
              fetchPriority="high"
            />
            <link
              rel="preload"
              as="image"
              href="/hero/duo.webp"
              imageSrcSet="/hero/duo-sm.webp 460w, /hero/duo.webp 820w"
              imageSizes="(max-width: 800px) 62vw, 410px"
              fetchPriority="high"
            />
            <link
              rel="preload"
              as="image"
              href="/hero/iphone.webp"
              imageSrcSet="/hero/iphone-sm.webp 210w, /hero/iphone.webp 420w"
              imageSizes="(max-width: 800px) 24vw, 160px"
              fetchPriority="high"
            />
            <link
              rel="preload"
              as="image"
              href="/hero/tidekeep.webp"
              imageSrcSet="/hero/tidekeep-sm.webp 260w, /hero/tidekeep.webp 680w"
              imageSizes="(max-width: 800px) 33vw, 220px"
            />
            <link
              rel="preload"
              as="image"
              href="/hero/oneamp-xmms.webp"
              imageSrcSet="/hero/oneamp-xmms-sm.webp 300w, /hero/oneamp-xmms.webp 550w"
              imageSizes="(max-width: 800px) 36vw, 264px"
            />
            <link
              rel="preload"
              as="image"
              href="/hero/oneamp-topaz.webp"
              imageSrcSet="/hero/oneamp-topaz-sm.webp 300w, /hero/oneamp-topaz.webp 550w"
              imageSizes="(max-width: 800px) 36vw, 264px"
            />
          </>
        ) : null}
      </head>

      <body>
        <SchemeProvider>
          <Slot />
          <ConditionalFooter />
        </SchemeProvider>
        {SITE_CONFIG.mode === 'preview' ? <CopyEdit /> : null}
      </body>
    </html>
  )
}

const ConditionalFooter = () => {
  const pathname = usePathname()
  const isHome = pathname === '/'
  const showFooter = isHome || pathname.startsWith('/blog')

  if (!showFooter) return null

  return (
    <div className="page-surface">
      <ContainerSm maxWidth={isHome ? 1040 : 1120}>
        <Footer />
      </ContainerSm>
    </div>
  )
}
