import Foundation

@MainActor
@objc(OneNavigationTransitions)
public final class OneNavigationTransitions: NSObject {
  private static var factories: [String: () -> NSObject] = [:]

  @objc(register:makeDelegate:)
  public static func register(_ name: String, makeDelegate: @escaping () -> NSObject) {
    precondition(!name.isEmpty)
    factories[name] = makeDelegate
  }

  @objc(makeDelegate:)
  public static func makeDelegate(_ name: String) -> NSObject? {
    factories[name]?()
  }
}
