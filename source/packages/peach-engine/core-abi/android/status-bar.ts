declare global {
  function __peachCall(
    op: 'statusBarHidden' | 'statusBarDarkContent',
    enabled: boolean,
  ): void
}

globalThis.nativeModuleProxy.StatusBarManager = {
  getConstants: () => ({ HEIGHT: __peachCall('deviceMetrics').safeArea.top }),
  setHidden: (hidden: boolean) => __peachCall('statusBarHidden', hidden),
  setStyle: (style?: string | null) =>
    __peachCall('statusBarDarkContent', style === 'dark-content'),
}

export {}
