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
  // resolve the game runtime's peer from this app in One 3.2.5
  alias: {
    web: {
      typegpu: 'typegpu',
      'typegpu/data': 'typegpu/data',
      'typegpu/std': 'typegpu/std',
    },
  },
  router: { root: 'app' },
} satisfies OneProjectOptions
