const call = globalThis.__peachCall
const bundleURL = call('bundleURL')

Object.assign(globalThis, {
  global: globalThis,
  __oneNativeHost: {
    bundleURL,
    reload: () => call('reload'),
    error: (message: string) => call('error', message),
  },
})
