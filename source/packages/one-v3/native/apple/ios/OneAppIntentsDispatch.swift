import Foundation

// what an App Intent of the app gets back when it hands work to JavaScript.
// the descriptions are bare sentences, so an intent can rethrow one and the
// system shows it as written.
public enum OneAppIntentError: Error, Equatable, Sendable {
  // the identifier is not listed under appIntents in the app's config
  case notConfigured(String)
  // the calling task, or OneAppIntents.cancel, ended the invocation
  case cancelled
  // no handler finished before the deadline
  case expired
  // the JavaScript handler threw; this is its message
  case failed(String)
}

extension OneAppIntentError: LocalizedError {
  public var errorDescription: String? {
    switch self {
    case .notConfigured(let identifier):
      return "\(identifier) is not an App Intents identifier of this app."
    case .cancelled: return "Cancelled."
    case .expired: return "The app took too long to respond."
    case .failed(let message): return message
    }
  }
}

@available(iOS 16, macOS 13, tvOS 16, watchOS 9, *)
extension OneAppIntentError: CustomLocalizedStringResourceConvertible {
  public var localizedStringResource: LocalizedStringResource {
    "\(errorDescription ?? "")"
  }
}

// the app's own App Intents reach JavaScript through here. the handler is the
// one JavaScript defines with One.AppIntents.defineAction for the same
// identifier, delivered the same way as a generated action: straight to a
// running handler, or held while One starts JavaScript without a window.
public enum OneAppIntents {
  // One's runtime carries the invocation. App code calls dispatch and cancel.
  @_spi(OneRuntime) public struct Transport: Sendable {
    public typealias Completion = @Sendable (Result<String, OneAppIntentError>) -> Void
    // starts an invocation and returns the name to cancel it by
    public var begin: @Sendable (String, String?, TimeInterval, @escaping Completion) -> String
    public var cancelInvocation: @Sendable (String) -> Void
    public var cancelIdentifier: @Sendable (String) -> Void

    public init(
      begin: @escaping @Sendable (String, String?, TimeInterval, @escaping Completion) -> String,
      cancelInvocation: @escaping @Sendable (String) -> Void,
      cancelIdentifier: @escaping @Sendable (String) -> Void
    ) {
      self.begin = begin
      self.cancelInvocation = cancelInvocation
      self.cancelIdentifier = cancelIdentifier
    }
  }

  private static let lock = NSLock()
  nonisolated(unsafe) private static var installed: Transport?

  @_spi(OneRuntime) public static func install(_ transport: Transport) {
    lock.withLock { installed = transport }
  }

  private static var transport: Transport? { lock.withLock { installed } }

  // the task that calls dispatch can be cancelled before, while, or after the
  // invocation starts. whichever side arrives second cancels it.
  private final class Invocation: @unchecked Sendable {
    private let lock = NSLock()
    private var id: String?
    private var cancelled = false

    // true when the task was already cancelled
    func start(_ id: String) -> Bool {
      lock.withLock {
        self.id = id
        return cancelled
      }
    }

    func cancel() -> String? {
      lock.withLock {
        cancelled = true
        return id
      }
    }
  }

  // sends payload to the JavaScript handler for identifier and returns what
  // it completes with. throws OneAppIntentError. cancelling the calling task,
  // as the system does when it cancels an intent, cancels the invocation.
  // timeout shortens the 20 second deadline; it cannot extend it.
  public static func dispatch(
    _ identifier: String,
    payload: String? = nil,
    timeout: TimeInterval? = nil
  ) async throws -> String {
    guard let transport else { throw OneAppIntentError.notConfigured(identifier) }
    if Task.isCancelled { throw OneAppIntentError.cancelled }
    let invocation = Invocation()
    return try await withTaskCancellationHandler {
      try await withCheckedThrowingContinuation { continuation in
        let id = transport.begin(identifier, payload, timeout ?? 0) { result in
          continuation.resume(with: result)
        }
        if invocation.start(id) { transport.cancelInvocation(id) }
      }
    } onCancel: {
      if let id = invocation.cancel() { transport.cancelInvocation(id) }
    }
  }

  // ends every unfinished invocation of identifier. each dispatch throws
  // OneAppIntentError.cancelled, and a handler that has the invocation sees
  // its signal abort.
  public static func cancel(_ identifier: String) {
    transport?.cancelIdentifier(identifier)
  }
}
