import ActivityKit
import Foundation
#if canImport(OneSwiftPackages)
import OneSwiftPackages
#elseif canImport(PeachOneControls)
import PeachOneControls
#endif
import UIKit
import WidgetKit

private struct WidgetRequest: Decodable {
  let id, title, status, value, subtitle, layout, url: String?
  let push, enabled: Bool?
}

private struct WidgetReply<Value: Encodable>: Encodable {
  let value: Value
}

private struct WidgetFailure: Error, Encodable {
  let code, message: String

  init(_ code: String, _ message: String) {
    self.code = code
    self.message = message
  }
}

private struct WidgetErrorReply: Encodable {
  let error: WidgetFailure
}

private struct ActivityToken: Encodable {
  let id, token: String
}

private func widgetActionPosted(
  _ center: CFNotificationCenter?,
  _ observer: UnsafeMutableRawPointer?,
  _ name: CFNotificationName?,
  _ object: UnsafeRawPointer?,
  _ userInfo: CFDictionary?
) {
  guard let observer else { return }
  let service = Unmanaged<OneWidgetsService>.fromOpaque(observer).takeUnretainedValue()
  Task { @MainActor in service.flushActions() }
}

@objc(OneNativeSource_OneWidgets)
@MainActor public final class OneWidgetsService: NSObject, OneNativeSourceDispatch {
  public required override init() {}
  public let contractHash = "one-widgets-1"

  private let actionName = "dev.onejs.widget.action" as CFString
  private var tokenTasks: [String: Task<Void, Never>] = [:]
  private var observingTokens = false
  private var foregroundObserver: NSObjectProtocol?

  public func call(_ module: String, _ method: String, _ argsJson: String) async throws -> String {
    do {
      let requests = try JSONDecoder().decode([WidgetRequest].self, from: Data(argsJson.utf8))
      guard module == "OneWidgets.Service", requests.count == 1, let request = requests.first else {
        throw WidgetFailure("widget_request", "Invalid widget request")
      }
      switch method {
      case "write":
        try write(request)
      case "start":
        return try json(WidgetReply(value: start(request)))
      case "update":
        try await activity(request.id).update(.init(state: state(request), staleDate: nil))
      case "end":
        let current = try activity(request.id)
        await current.end(nil, dismissalPolicy: .immediate)
        tokenTasks.removeValue(forKey: current.id)?.cancel()
      case "pushToken":
        let current = try activity(request.id)
        return try json(WidgetReply(value: current.pushToken.map(tokenString)))
      case "claimActions":
        return try json(WidgetReply(value: drainActions()))
      case "observeTokens":
        setTokenObservation(request.enabled == true)
      case "observeActions":
        try setActionObservation(request.enabled == true)
      default:
        throw WidgetFailure("widget_request", "Unknown widget operation")
      }
      return try json(WidgetReply<String?>(value: nil))
    } catch let failure as WidgetFailure {
      return try json(WidgetErrorReply(error: failure))
    }
  }

  private func json<Value: Encodable>(_ value: Value) throws -> String {
    String(decoding: try JSONEncoder().encode(value), as: UTF8.self)
  }

  private func appGroup() throws -> UserDefaults {
    guard let defaults = UserDefaults(suiteName: OneWidgetContract.appGroup) else {
      throw WidgetFailure("app_group", "Cannot open the configured App Group")
    }
    return defaults
  }

  private func write(_ request: WidgetRequest) throws {
    let defaults = try appGroup()
    let data = OneWidgetContract.Data(
      title: request.title ?? "",
      value: request.value ?? "",
      subtitle: request.subtitle ?? "",
      layout: request.layout
    )
    do {
      defaults.set(try JSONEncoder().encode(data), forKey: OneWidgetContract.dataKey)
    } catch {
      throw WidgetFailure("widget_write", error.localizedDescription)
    }
    WidgetCenter.shared.reloadTimelines(ofKind: OneWidgetContract.kind)
  }

  private func state(_ request: WidgetRequest) -> OneWidgetContract.Attributes.ContentState {
    .init(status: request.status ?? "", value: request.value ?? "", layout: request.layout)
  }

  private func start(_ request: WidgetRequest) throws -> String {
    guard ActivityAuthorizationInfo().areActivitiesEnabled else {
      throw WidgetFailure("activities_disabled", "Live Activities are disabled")
    }
    guard let title = request.title else {
      throw WidgetFailure("widget_request", "A Live Activity title is required")
    }
    do {
      let activity = try Activity<OneWidgetContract.Attributes>.request(
        attributes: .init(title: title, url: request.url),
        content: .init(state: state(request), staleDate: nil),
        pushType: request.push == true ? .token : nil
      )
      if observingTokens { observeToken(activity) }
      return activity.id
    } catch {
      throw WidgetFailure("activity_start", error.localizedDescription)
    }
  }

  private func activity(_ id: String?) throws -> Activity<OneWidgetContract.Attributes> {
    guard let id, let activity = Activity<OneWidgetContract.Attributes>.activities.first(where: { $0.id == id }) else {
      throw WidgetFailure("activity_missing", "Live Activity not found")
    }
    return activity
  }

  private func tokenString(_ token: Data) -> String {
    token.map { String(format: "%02x", $0) }.joined()
  }

  private func setTokenObservation(_ enabled: Bool) {
    guard observingTokens != enabled else { return }
    observingTokens = enabled
    if enabled {
      for activity in Activity<OneWidgetContract.Attributes>.activities { observeToken(activity) }
    } else {
      for task in tokenTasks.values { task.cancel() }
      tokenTasks.removeAll()
    }
  }

  private func observeToken(_ activity: Activity<OneWidgetContract.Attributes>) {
    guard tokenTasks[activity.id] == nil else { return }
    tokenTasks[activity.id] = Task { [weak self] in
      for await token in activity.pushTokenUpdates {
        guard let self, observingTokens, !Task.isCancelled else { return }
        emit("tokens", ActivityToken(id: activity.id, token: tokenString(token)))
      }
    }
  }

  private func setActionObservation(_ enabled: Bool) throws {
    if enabled {
      guard foregroundObserver == nil else { return }
      _ = try appGroup()
      CFNotificationCenterAddObserver(
        CFNotificationCenterGetDarwinNotifyCenter(),
        Unmanaged.passUnretained(self).toOpaque(),
        widgetActionPosted,
        actionName,
        nil,
        .deliverImmediately
      )
      foregroundObserver = NotificationCenter.default.addObserver(
        forName: UIApplication.didBecomeActiveNotification, object: nil, queue: .main
      ) { [weak self] _ in
        Task { @MainActor in self?.flushActions() }
      }
      flushActions()
    } else if let foregroundObserver {
      NotificationCenter.default.removeObserver(foregroundObserver)
      self.foregroundObserver = nil
      CFNotificationCenterRemoveObserver(
        CFNotificationCenterGetDarwinNotifyCenter(),
        Unmanaged.passUnretained(self).toOpaque(),
        CFNotificationName(actionName),
        nil
      )
    }
  }

  fileprivate func flushActions() {
    guard foregroundObserver != nil, let actions = try? drainActions() else { return }
    for action in actions { emit("actions", action) }
  }

  private func drainActions() throws -> [OneWidgetContract.Action] {
    let defaults = try appGroup()
    var actions: [OneWidgetContract.Action] = []
    for key in defaults.dictionaryRepresentation().keys where key.hasPrefix(OneWidgetContract.actionKeyPrefix) {
      guard let data = defaults.data(forKey: key) else { continue }
      defaults.removeObject(forKey: key)
      if let action = try? JSONDecoder().decode(OneWidgetContract.Action.self, from: data) {
        actions.append(action)
      }
    }
    return actions.sorted { $0.timestampMs < $1.timestampMs }
  }

  private func emit<Value: Encodable>(_ event: String, _ value: Value) {
    guard let args = try? json([value]) else { return }
    OneNativeSourceEmitter.send("OneNativeSource.OneWidgets.Service." + event, args)
  }
}
