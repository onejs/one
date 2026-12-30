import { OneError, nativeOneError } from './errors'

// native failures cross nitro as one message, "<code>: <Namespace>.<verb>:
// <detail>", and android appends a newline to every rejection. sync throws add
// a "<Hybrid>.<method>(...): " prefix ahead of the code instead. this trims
// the newline and throws the class for the code.
export function rethrowNativeError(error: unknown): never {
  if (error instanceof Error && !(error instanceof OneError)) {
    const message = error.message.trimEnd()
    const coded = /(?:^|:\s)((?:E|ERR)_[A-Z0-9_]+): ([\s\S]*)$/.exec(message)
    if (coded) throw nativeOneError(coded[1], coded[2], { cause: error })
    error.message = message
  }
  throw error
}

export function missingNativeBuild(operation: string): Error {
  return new Error(`${operation} needs an iOS or Android build`)
}

export function unavailableOnMac(operation: string): Error {
  return new Error(`${operation} is unavailable on macOS`)
}
