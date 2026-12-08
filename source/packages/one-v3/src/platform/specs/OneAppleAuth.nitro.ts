import type {
  AppleAuthScope,
  AppleCredentialState,
  AppleRealUserStatus,
  AppleAuthFullName,
  AppleAuthCredential,
  AppleAuthResultType,
  AppleAuthResult,
  AppleAuthSignInOptions,
} from '../auth/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneAppleAuth extends HybridObject<{ ios: 'swift'; android: 'kotlin' }> {
  isAvailable(): boolean
  signIn(options: AppleAuthSignInOptions): Promise<AppleAuthResult>
  getCredentialState(user: string): Promise<AppleCredentialState>
}
