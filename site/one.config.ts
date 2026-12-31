import { existsSync } from 'node:fs'
import type { OneProjectOptions } from 'one'

export default {
  routesDirectory: 'app',
  react: {
    compiler: process.env.NODE_ENV === 'production',
  },
  style: {
    media: {
      xl: '(max-width: 1450px)',
      lg: '(max-width: 1180px)',
      md: '(max-width: 1020px)',
      sm: '(max-width: 800px)',
      xs: '(max-width: 660px)',
      xxs: '(max-width: 390px)',
      gtXs: '(min-width: 661px)',
      gtSm: '(min-width: 801px)',
      gtMd: '(min-width: 981px)',
      gtLg: '(min-width: 1181px)',
      gtXl: '(min-width: 1451px)',
    },
  },
  web: {
    defaultRenderMode: 'ssg',
    inlineLayoutCSS: true,
    deploy: process.env.ONE_DEPLOY === 'cloudflare' ? 'cloudflare' : 'node',
    redirects: [
      ...(!existsSync(new URL('./data/native/android-menu.mdx', import.meta.url))
        ? [
            {
              source: '/native/android-menu',
              destination: '/docs/ui-menu',
              permanent: false,
            },
          ]
        : []),
      {
        source: '/docs/ui-overlays',
        destination: '/docs/ui-dialog',
        permanent: true,
      },
      {
        source: '/docs',
        destination: '/docs/introduction',
        permanent: true,
      },
      {
        source: '/docs/installation',
        destination: '/docs/quick-start',
        permanent: true,
      },
      {
        source: '/blog/version-one-rc1',
        destination: '/blog/version-one',
        permanent: true,
      },
      {
        source: '/docs/native-features',
        destination: '/native',
        permanent: true,
      },
      {
        source: '/docs/metro-mode',
        destination: '/docs/upgrade',
        permanent: true,
      },
      ...['useStack', 'useTabs', 'useDrawer'].map((hook) => ({
        source: `/docs/hooks-${hook}`,
        destination: '/docs/hooks-useScreen',
        permanent: true,
      })),
      {
        source: '/docs/guides-tamagui',
        destination: '/docs/styling',
        permanent: true,
      },
      {
        source: '/docs/guides-eas',
        destination: '/docs/native',
        permanent: true,
      },
      {
        source: '/docs/guides-migrating-create-react-app-cra-to-vite-with-one',
        destination: '/docs/quick-start',
        permanent: true,
      },
      {
        source: '/docs/native-source-expo',
        destination: '/docs/native-source',
        permanent: true,
      },
      {
        source: '/docs/native-platforms',
        destination: '/native/platform-support',
        permanent: true,
      },
    ],
  },
  router: {
    experimental: {
      typedRoutesGeneration: 'runtime',
    },
  },
} satisfies OneProjectOptions
