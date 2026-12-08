import type {
  BackgroundTaskKind,
  BackgroundTaskInvocation,
  PendingBackgroundTask,
} from '../background-tasks/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneBackgroundTasks extends HybridObject<{
  ios: 'swift'
  android: 'kotlin'
}> {
  submit(
    identifier: string,
    earliestBeginDateMs?: number,
    requiresNetworkConnectivity?: boolean,
    requiresExternalPower?: boolean,
  ): Promise<void>
  getPending(): Promise<PendingBackgroundTask[]>
  cancel(identifier: string): void
  addTaskListener(
    onLaunch: (invocation: BackgroundTaskInvocation) => void,
    onExpire: (executionId: string) => void,
  ): () => void
  complete(executionId: string, success: boolean): void
}
