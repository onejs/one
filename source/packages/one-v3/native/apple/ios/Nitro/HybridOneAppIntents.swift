import Foundation
import NitroModules
#if canImport(OneSwiftPackages)
@_spi(OneRuntime) import OneSwiftPackages
#endif

@objc(OneAppIntentsCoordinator)
public final class OneAppIntentsCoordinator: NSObject {
  @objc public static let shared = OneAppIntentsCoordinator()
  private static let handlerTimeoutSeconds: TimeInterval = 20

  // how an invocation ends
  private enum Outcome {
    case result(String)
    case failed(String)
    case notConfigured
    case expired(TimeInterval)
    case cancelled
  }

  private struct Running {
    let identifier: String
    let text: String?
    let finish: (Outcome) -> Void
    let limit: TimeInterval
    let deadline: DispatchTime
    // the same instant on the wall clock, in milliseconds, for JavaScript
    let deadlineMs: Double
    var delivered: Bool

    // A busy main queue can run a claim or completion before the overdue timer.
    var pending: Bool { !delivered && .now() < deadline }

    func timeout() { finish(.expired(limit)) }
  }

  private struct Listener {
    let id: UUID
    let callback: (AppIntentInvocation) -> Void
  }

  private var startHost: (() -> Void)?
  private var listeners: [String: Listener] = [:]
  private var endListeners: [UUID: (String, String) -> Void] = [:]
  private var running: [String: Running] = [:]

  private override init() {
    super.init()
    // app Swift calls OneAppIntents.dispatch, in the module its packages
    // compile against. that module cannot see this one, so hand it the way in.
    OneAppIntents.install(
      .init(
        begin: { identifier, payload, timeout, completion in
          OneAppIntentsCoordinator.shared.start(
            identifier: identifier, text: payload, timeout: timeout
          ) { outcome in
            switch outcome {
            case .result(let output): completion(.success(output))
            case .failed(let message): completion(.failure(.failed(message)))
            case .notConfigured: completion(.failure(.notConfigured(identifier)))
            case .expired: completion(.failure(.expired))
            case .cancelled: completion(.failure(.cancelled))
            }
          }
        },
        cancelInvocation: { OneAppIntentsCoordinator.shared.cancel(executionId: $0) },
        cancelIdentifier: { OneAppIntentsCoordinator.shared.cancel(identifier: $0) }))
  }

  private var configuredIds: [String] {
    Bundle.main.object(forInfoDictionaryKey: "OneAppIntentIdentifiers") as? [String] ?? []
  }

  @objc(registerWithStartHost:)
  public func register(startHost: @escaping () -> Void) {
    precondition(Thread.isMainThread)
    self.startHost = startHost
    if running.values.contains(where: { $0.pending }) { startHost() }
  }

  @objc(performWithIdentifier:text:completion:)
  public func perform(
    identifier: String,
    text: String?,
    completion: @escaping (String?, NSError?) -> Void
  ) {
    begin(identifier: identifier, text: text, timeout: 0, completion: completion)
  }

  // perform, with the name to cancel the invocation by. a timeout above zero
  // shortens the deadline.
  @objc(beginWithIdentifier:text:timeout:completion:)
  @discardableResult
  public func begin(
    identifier: String,
    text: String?,
    timeout: TimeInterval,
    completion: @escaping (String?, NSError?) -> Void
  ) -> String {
    start(identifier: identifier, text: text, timeout: timeout) { outcome in
      switch outcome {
      case .result(let output): completion(output, nil)
      case .failed(let message):
        completion(nil, Self.error(2, "E_APP_INTENTS_HANDLER: \(message)", .failed(message)))
      case .notConfigured:
        completion(nil, Self.error(2, "E_APP_INTENTS_INPUT: action is not configured",
          .notConfigured(identifier)))
      case .expired(let limit):
        completion(nil, Self.error(1,
          "E_APP_INTENTS_TIMEOUT: action handler did not finish within "
            + String(format: "%g", limit) + " seconds", .expired))
      case .cancelled:
        completion(nil, Self.error(4, "E_APP_INTENTS_CANCELLED: action was cancelled", .cancelled))
      }
    }
  }

  @objc(cancelExecution:)
  public func cancel(executionId: String) {
    DispatchQueue.main.async { self.end(executionId, cancelled: true) }
  }

  @objc(cancelIdentifier:)
  public func cancel(identifier: String) {
    DispatchQueue.main.async {
      for (executionId, request) in self.running where request.identifier == identifier {
        self.end(executionId, cancelled: true)
      }
    }
  }

  private func start(
    identifier: String,
    text: String?,
    timeout: TimeInterval,
    finish: @escaping (Outcome) -> Void
  ) -> String {
    let limit = timeout > 0
      ? min(timeout, Self.handlerTimeoutSeconds) : Self.handlerTimeoutSeconds
    let deadline = DispatchTime.now() + limit
    let deadlineMs = ((Date().timeIntervalSince1970 + limit) * 1000).rounded()
    let executionId = UUID().uuidString
    DispatchQueue.main.async {
      guard self.configuredIds.contains(identifier) else { return finish(.notConfigured) }
      let request = Running(
        identifier: identifier, text: text, finish: finish, limit: limit,
        deadline: deadline, deadlineMs: deadlineMs, delivered: false)
      guard request.pending else { return request.timeout() }
      self.running[executionId] = request
      DispatchQueue.main.asyncAfter(deadline: deadline) {
        self.end(executionId, cancelled: false)
      }
      if let listener = self.listeners[identifier] {
        if let invocation = self.claim(executionId) { listener.callback(invocation) }
      } else {
        self.startHost?()
      }
    }
    return executionId
  }

  // the deadline or a cancellation ends an invocation before its handler does.
  // a handler that already has it hears that its result no longer matters.
  private func end(_ executionId: String, cancelled: Bool) {
    guard let request = running.removeValue(forKey: executionId) else { return }
    if cancelled { request.finish(.cancelled) } else { request.timeout() }
    guard request.delivered else { return }
    for listener in endListeners.values {
      listener(executionId, cancelled ? "cancelled" : "expired")
    }
  }

  // the description keeps its code for callers that read it. the failure
  // reason is the sentence a person should see.
  private static func error(_ code: Int, _ message: String, _ shown: OneAppIntentError) -> NSError {
    NSError(domain: "OneAppIntents", code: code, userInfo: [
      NSLocalizedDescriptionKey: message,
      NSLocalizedFailureReasonErrorKey: shown.errorDescription ?? message,
    ])
  }

  private func claim(_ executionId: String) -> AppIntentInvocation? {
    guard var request = running[executionId], request.pending else { return nil }
    request.delivered = true
    running[executionId] = request
    return AppIntentInvocation(executionId: executionId,
      identifier: request.identifier, text: request.text, deadline: request.deadlineMs)
  }

  fileprivate func addListener(
    _ identifier: String,
    callback: @escaping (AppIntentInvocation) -> Void
  ) throws -> () -> Void {
    precondition(Thread.isMainThread)
    guard configuredIds.contains(identifier) else {
      throw oneNativeError("E_APP_INTENTS_INPUT", "AppIntents.defineAction: action is not configured")
    }
    let id = UUID()
    listeners[identifier] = Listener(id: id, callback: callback)
    return { [weak self] in
      DispatchQueue.main.async {
        guard self?.listeners[identifier]?.id == id else { return }
        self?.listeners.removeValue(forKey: identifier)
      }
    }
  }

  fileprivate func addEndListener(_ callback: @escaping (String, String) -> Void) -> () -> Void {
    precondition(Thread.isMainThread)
    let id = UUID()
    endListeners[id] = callback
    return { [weak self] in
      DispatchQueue.main.async { self?.endListeners.removeValue(forKey: id) }
    }
  }

  fileprivate func claimPending(_ identifier: String) throws -> [AppIntentInvocation] {
    precondition(Thread.isMainThread)
    guard configuredIds.contains(identifier) else {
      throw oneNativeError("E_APP_INTENTS_INPUT", "AppIntents.defineAction: action is not configured")
    }
    let ids = running.compactMap { executionId, request in
      request.identifier == identifier ? executionId : nil
    }
    return ids.compactMap(claim)
  }

  // true when this completion became the invocation's outcome. false when the
  // invocation already ended: completed, cancelled, or past its deadline.
  fileprivate func complete(_ executionId: String, success: Bool, output: String) -> Bool {
    precondition(Thread.isMainThread)
    guard let request = running.removeValue(forKey: executionId) else { return false }
    if .now() >= request.deadline {
      request.timeout()
      return false
    }
    request.finish(success ? .result(output) : .failed(output))
    return true
  }
}

final class HybridOneAppIntents: HybridOneAppIntentsSpec {
  private func onMain<T>(_ work: () throws -> T) rethrows -> T {
    if Thread.isMainThread { return try work() }
    return try DispatchQueue.main.sync(execute: work)
  }

  func addInvocationListener(
    identifier: String,
    listener: @escaping (AppIntentInvocation) -> Void
  ) throws -> () -> Void {
    try onMain { try OneAppIntentsCoordinator.shared.addListener(identifier, callback: listener) }
  }

  func addEndListener(listener: @escaping (String, String) -> Void) throws -> () -> Void {
    onMain { OneAppIntentsCoordinator.shared.addEndListener(listener) }
  }

  func claimPending(identifier: String) throws -> [AppIntentInvocation] {
    try onMain { try OneAppIntentsCoordinator.shared.claimPending(identifier) }
  }

  func complete(executionId: String, success: Bool, output: String) throws -> Bool {
    onMain {
      OneAppIntentsCoordinator.shared.complete(executionId, success: success, output: output)
    }
  }
}
