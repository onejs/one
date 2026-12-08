// platforms without an app settings page
export const openSettings = (): Promise<void> =>
  Promise.reject(new Error('openSettings: this platform has no app settings page'))
