globalThis.nativeModuleProxy.DevSettings = {
  reload: () => {
    if (__DEV__) globalThis.__oneNativeHost.reload()
  },
}

export {}
