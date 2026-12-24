import { appleLinkingIOS } from '@one/runtime/one/apple-linking.ios'
import { hostWebView } from './hostWebView'

export const WebView = hostWebView(
  (url) => void appleLinkingIOS.open(url).catch(console.error),
)
