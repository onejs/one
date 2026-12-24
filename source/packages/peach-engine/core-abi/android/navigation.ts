import {
  androidLinking,
  openSettings,
  showAndroidAlert,
} from '@one/runtime/android/navigation'

declare global {
  function __peachCall(op: 'defaultBack'): void
}

globalThis.nativeModuleProxy.IntentAndroid = {
  getInitialURL: androidLinking.initialURL,
  openURL: androidLinking.open,
  async canOpenURL(url: string) {
    return __peachCall('canOpenURL', url)
  },
  openSettings,
}

globalThis.nativeModuleProxy.DeviceEventManager = {
  invokeDefaultBackPressHandler: () => __peachCall('defaultBack'),
}

globalThis.nativeModuleProxy.ShareModule = {
  getConstants: () => ({}),
  async share(content: { title?: string; message?: string }, dialogTitle?: string) {
    if (!__peachCall('showShare', content.title, content.message, dialogTitle))
      throw new Error('Failed to open share dialog')
    return { action: 'sharedAction' }
  },
}

globalThis.nativeModuleProxy.DialogManagerAndroid = {
  getConstants: () => ({
    buttonClicked: 'buttonClicked',
    dismissed: 'dismissed',
    buttonPositive: -1,
    buttonNegative: -2,
    buttonNeutral: -3,
  }),
  showAlert(
    options: Parameters<typeof showAndroidAlert>[0],
    onError: (message: string) => void,
    onAction: Parameters<typeof showAndroidAlert>[1],
  ) {
    if (!showAndroidAlert(options, onAction)) {
      onError('Android cannot show an alert without an active window')
    }
  },
}
