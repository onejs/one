import Foundation
import NitroModules
// the native controls build compiles OneAppIntentsDispatch.swift into this
// module, where OneSwiftPackages is not a module of its own
#if canImport(OneSwiftPackages)
@_spi(OneRuntime) import OneSwiftPackages
#endif

@objc(OneAppIntentsCoordinator)
public final class OneAppIntentsCoordinator: NSObject {
  @objc public static let shared = OneAppIntentsCoordinator()
  private static let handlerTimeoutSeconds: TimeInterval = 20

  private struct Running {
    let identifier: String
    let text: String?
    let finish: OneAppIntents.Transport.Completion
    let deadline: DispatchTime
    // the same instant on the wall clock, in milliseconds, for JavaScript
    let deadlineMs: Double
    var delivered: Bool

    // A busy main queue can run a claim or completion before the overdue timer.
    var pending: Bool { !delivered && .now() < deadline }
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
        begin: { OneAppIntentsCoordinator.shared.start(identifier: $0, text: $1, timeout: $2, finish: $3) },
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

  func cancel(executionId: String) {
    DispatchQueue.main.async { self.end(executionId, cancelled: true) }
  }

  func cancel(identifier: String) {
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
    finish: @escaping OneAppIntents.Transport.Completion
  ) -> String {
    let limit = timeout > 0
      ? min(timeout, Self.handlerTimeoutSeconds) : Self.handlerTimeoutSeconds
    let deadline = DispatchTime.now() + limit
    let deadlineMs = ((Date().timeIntervalSince1970 + limit) * 1000).rounded()
    let executionId = UUID().uuidString
    DispatchQueue.main.async {
      guard self.configuredIds.contains(identifier) else {
        return finish(.failure(.notConfigured(identifier)))
      }
      let request = Running(
        identifier: identifier, text: text, finish: finish,
        deadline: deadline, deadlineMs: deadlineMs, delivered: false)
      guard request.pending else { return finish(.failure(.expired)) }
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
    request.finish(.failure(cancelled ? .cancelled : .expired))
    guard request.delivered else { return }
    for listener in endListeners.values {
      listener(executionId, cancelled ? "cancelled" : "expired")
    }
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
    guard let request = running[executionId] else { return false }
    // overdue: end it as the deadline would, so JavaScript hears the same report
    if .now() >= request.deadline {
      end(executionId, cancelled: false)
      return false
    }
    running.removeValue(forKey: executionId)
    request.finish(success ? .success(output) : .failure(.failed(output)))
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
