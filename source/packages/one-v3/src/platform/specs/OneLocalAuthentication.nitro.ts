import type {
  LocalBiometryType,
  LocalAuthenticationStatus,
} from '../local-authentication/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

// the biometric policy of LocalAuthentication. a successful evaluation
// resolves true; a user cancellation resolves false; other failures reject.
export interface OneLocalAuthentication extends HybridObject<{ android: 'kotlin' }> {
  canEvaluatePolicy(): LocalAuthenticationStatus
  evaluatePolicy(reason: string): Promise<boolean>
}
