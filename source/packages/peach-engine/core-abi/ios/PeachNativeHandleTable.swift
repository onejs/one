import Foundation

// resolves a host lease to a borrowed One.SDK handle. the host revokes the lease
// when it retires the object, after which calls through the handle fail.
@objc(OneSDKTable_OneHost) final class OneSDKTable_OneHost: NSObject, OneSDKTable {
  @MainActor func observe(_ id: Int64, _ call: OneSDKCall, _ emit: @escaping (Any) -> Void) throws -> OneSDKSubscription {
    throw OneSDKError.unknownSymbol("OneHost.\(id)")
  }

  func argumentNames(_ id: Int64) -> [String] { [] }

  func sync(_ id: Int64, _ call: OneSDKCall) throws -> Any {
    throw OneSDKError.unknownSymbol("OneHost.\(id)")
  }

  func async(_ id: Int64, _ call: OneSDKCall) async throws -> Any {
    guard id == 0 else { throw OneSDKError.unknownSymbol("OneHost.\(id)") }
    let lease: String = try call.arg(0, or: "")
    guard let object = PeachNativeHandles.object(forLease: lease) else { return NSNull() }
    return OneSDKHandleBox(borrowing: object as AnyObject, lease: lease) {
      PeachNativeHandles.object(forLease: lease).map { $0 as AnyObject }
    }
  }
}
