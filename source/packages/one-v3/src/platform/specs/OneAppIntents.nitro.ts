import type { AppIntentInvocation } from '../app-intents/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneAppIntents extends HybridObject<{ ios: 'swift' }> {
  addInvocationListener(
    identifier: string,
    listener: (invocation: AppIntentInvocation) => void,
  ): () => void
  // an invocation JavaScript took ended before its handler completed it.
  // reason is 'cancelled' or 'expired'.
  addEndListener(listener: (executionId: string, reason: string) => void): () => void
  claimPending(identifier: string): AppIntentInvocation[]
  // true when native took this completion as the invocation's outcome
  complete(executionId: string, success: boolean, output: string): boolean
}
