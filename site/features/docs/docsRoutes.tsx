export const docsRoutes = [
  {
    pages: [
      { title: 'Introduction', route: '/docs/introduction' },
      { title: 'Quick start', route: '/docs/quick-start' },
      { title: 'Benchmarks', route: '/docs/benchmarks' },
      { title: 'Status', route: '/docs/status' },
      { title: 'Upgrade from v2', route: '/docs/upgrade' },
    ],
  },

  {
    title: 'Core model',
    pages: [
      { title: 'How the runtime works', route: '/docs/runtime' },
      { title: 'App model and One UI', route: '/docs/app-model' },
      { title: 'CSS: The Good Parts', route: '/docs/css-the-good-parts' },
      { title: 'Styling reference', route: '/docs/styling-reference' },
      { title: 'Styling', route: '/docs/styling' },
      { title: 'Data and sync', route: '/docs/data' },
      { title: 'TypeScript', route: '/docs/typescript' },
      { title: 'Routing', route: '/docs/routing' },
      { title: 'Render modes', route: '/docs/render-modes' },
      { title: 'Loaders', route: '/docs/routing-loader' },
      { title: 'Server Components', route: '/docs/server-components' },
      { title: 'Markdown with components', route: '/docs/markdown' },
    ],
  },

  {
    title: 'Graphics and native',
    pages: [
      { title: 'Graphics', route: '/docs/graphics' },
      { title: 'Stage and skins', route: '/docs/stage-and-skins' },
      { title: 'Native capabilities', route: '/docs/native' },
      { title: 'Over-the-air updates', route: '/docs/guides-ota-updates' },
      { title: 'Desktop apps', route: '/docs/guides-desktop-native' },
      { title: 'Android builds', route: '/docs/guides-android-native' },
      { title: 'Swift and Kotlin', route: '/docs/native-source' },
    ],
  },

  {
    title: 'Testing, profiling, and agents',
    pages: [
      { title: 'Testing', route: '/docs/testing' },
      { title: 'Dev tools', route: '/docs/dev-tools' },
    ],
  },

  {
    title: 'Reference',
    pages: [
      { title: 'Configuration', route: '/docs/configuration' },
      { title: 'CLI', route: '/docs/cli' },
      { title: 'Environment', route: '/docs/environment' },
      { title: 'Guides', route: '/docs/guides' },
      { title: 'FAQ', route: '/docs/faq' },
      { title: 'Common issues', route: '/docs/common-issues' },
    ],
  },
]

export const allDocsRoutes = docsRoutes.flatMap((x) => x.pages || [])
export const allNotPending = allDocsRoutes.filter((x) => !x['pending'])
