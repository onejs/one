import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'IntentFixture' },
  setupFile: { native: './setup.ts' },
  native: {
    reactNative: false,
    app: {
      ios: {
        bundleId: 'dev.onejs.intentfixture',
        appIntents: {
          actions: [
            {
              id: 'fixture.echo',
              title: 'Echo Text',
              textParameterTitle: 'Text',
              shortcutPhrase: 'Echo text in {app}',
            },
            {
              id: 'fixture.show',
              title: 'Show Destination',
              openAppWhenRun: true,
              shortcutPhrase: 'Show destination in {app}',
            },
          ],
        },
      },
    },
  },
} satisfies OneProjectOptions
