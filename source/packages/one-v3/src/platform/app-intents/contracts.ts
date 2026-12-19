export interface AppIntentInvocation {
  executionId: string
  identifier: string
  text?: string
  // epoch milliseconds after which native reports a timeout
  deadline: number
}

// what a handler learns about the run it is serving, shaped like a
// BackgroundTasks handler's argument
export interface AppIntentContext {
  // epoch milliseconds after which the system is told the action timed out
  deadline: number
  // aborts when the system cancels the intent or the deadline passes
  signal: AbortSignal
}

export type AppIntentHandler = (
  text: string | null,
  context: AppIntentContext,
) => string | Promise<string>
