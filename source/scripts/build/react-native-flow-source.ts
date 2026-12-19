import { posixSeparators } from '@one/host-paths'

// react-native publishes its modules as Flow-typed JavaScript, which esbuild cannot parse
export function isReactNativeFlowSource(path: string) {
  return path.endsWith('.js') && posixSeparators(path).includes('/react-native/')
}
