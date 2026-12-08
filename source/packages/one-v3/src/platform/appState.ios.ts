import { AppState as appleAppState } from '@one/runtime/one/apple-lifecycle.ios'
import type { AppStateService } from './appStateContract'

export const AppState: AppStateService = appleAppState
