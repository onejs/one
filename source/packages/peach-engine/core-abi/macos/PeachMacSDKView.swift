import AppKit

@objc(PeachMacSDKView)
@MainActor
final class PeachMacSDKView: NSObject {
  private static var nextID = 0
  private static weak var pending: NSView?

  static func stage(_ view: NSView) -> Int {
    nextID += 1
    pending = view
    return nextID
  }

  @objc static func takeView(_ id: Int) -> NSView? {
    guard id == nextID else { return nil }
    let view = pending
    pending = nil
    return view
  }
}

@objc(OneSDKTable_OneMacViews)
final class OneMacViews: NSObject, OneSDKTable {
  func argumentNames(_ id: Int64) -> [String] { id == 0 ? ["view"] : [] }

  func sync(_ id: Int64, _ call: OneSDKCall) throws -> Any {
    guard id == 0 else { throw OneSDKError.unknownSymbol("OneMacViews #\(id)") }
    guard Thread.isMainThread else {
      throw OneSDKError.unsupported("AppKitView must mount on the main thread")
    }
    return try MainActor.assumeIsolated {
      let view: NSView = try call.arg(0)
      return call.out(Double(PeachMacSDKView.stage(view)))
    }
  }

  func async(_ id: Int64, _ call: OneSDKCall) async throws -> Any {
    throw OneSDKError.unknownSymbol("OneMacViews #\(id)")
  }

  @MainActor
  func observe(_ id: Int64, _ call: OneSDKCall, _ emit: @escaping (Any) -> Void) throws -> OneSDKSubscription {
    throw OneSDKError.unknownSymbol("OneMacViews #\(id)")
  }
}
