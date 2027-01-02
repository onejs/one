import type { OneProjectOptions } from 'one'

export default {
  app: {
    name: 'Tidekeep',
    scheme: 'tidekeep',
    icon: './assets/icon.png',
  },
  native: {
    app: {
      // it is always night in the game
      userInterfaceStyle: 'dark',
      // the title screen's night sea, the colour the game first appears on
      splash: {
        source: './assets/splash.png',
        resizeMode: 'cover',
        backgroundColor: '#070c1a',
      },
      ios: { bundleId: 'dev.onejs.tidekeep' },
      android: { applicationId: 'dev.onejs.tidekeep' },
    },
  },
  router: { root: 'app' },
} satisfies OneProjectOptions
