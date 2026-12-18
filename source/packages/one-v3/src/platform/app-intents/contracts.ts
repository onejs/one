export interface AppIntentInvocation {
  executionId: string
  identifier: string
  text?: string
  // epoch milliseconds after which native reports a timeout
  deadline: number
}

// what a handler learns about the run it is serving
export interface AppIntentContext {
  // names this run. no two runs share one.
  id: string
  identifier: string
  // epoch milliseconds after which the system is told the action timed out
  deadline: number
  // aborts when the system cancels the intent or the deadline passes
  signal: AbortSignal
  // why the signal aborted, once it has
  ended?: 'cancelled' | 'expired'
  // finish now instead of by returning. true when native took the result, so
  // the handler can go on to present UI; false when the run had already ended.
  complete(output?: string): boolean
  // finish now with a failure the system reports. true when native took it.
  fail(message: string): boolean
}

export type AppIntentHandler = (
  text: string | null,
  invocation: AppIntentContext,
) => string | void | Promise<string | void>
