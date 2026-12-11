import type { OneProjectOptions } from 'one'

export default {
  app: {
    name: 'Tidekeep',
    scheme: 'tidekeep',
  },
  native: {
    app: {
      ios: { bundleId: 'dev.onejs.tidekeep' },
      android: { applicationId: 'dev.onejs.tidekeep' },
    },
  },
  router: { root: 'app' },
} satisfies OneProjectOptions
