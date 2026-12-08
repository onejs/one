import Foundation
import NitroModules

final class HybridOneAdaptive: HybridOneAdaptiveSpec {
  private let lock = NSLock()
  private var observers: [UUID: NSObjectProtocol] = [:]

  deinit {
    for observer in observers.values {
      NotificationCenter.default.removeObserver(observer)
    }
  }

  private static func sizeClass(_ value: PeachMacSizeClass) -> UserInterfaceSizeClass {
    switch value {
    case .compact: return .compact
    case .regular: return .regular
    default: return .unspecified
    }
  }

  private static func readSizeClass() -> SizeClass {
    let traits = peachMacAdaptiveTraits()
    return SizeClass(horizontal: sizeClass(traits.horizontal), vertical: sizeClass(traits.vertical))
  }

  private static func readHinge() -> HingeState? {
    let traits = peachMacAdaptiveTraits()
    switch traits.hinge {
    case .closed: return HingeState(status: .closed, angle: traits.hingeAngle)
    case .open: return HingeState(status: .fullyopen, angle: traits.hingeAngle)
    default: return nil
    }
  }

  func getInitialSizeClass() throws -> SizeClass { Self.readSizeClass() }
  func getInitialHinge() throws -> HingeState? { Self.readHinge() }

  func getSizeClass() throws -> Promise<SizeClass> {
    Promise.async { Self.readSizeClass() }
  }

  func getHinge() throws -> Promise<HingeState?> {
    Promise.async { Self.readHinge() }
  }

  func addSizeClassListener(listener: @escaping (SizeClass) -> Void) throws -> () -> Void {
    subscribe(hinge: false) { listener(Self.readSizeClass()) }
  }

  func addHingeListener(listener: @escaping (HingeState?) -> Void) throws -> () -> Void {
    subscribe(hinge: true) { listener(Self.readHinge()) }
  }

  private func subscribe(hinge: Bool, listener: @escaping () -> Void) -> () -> Void {
    let id = UUID()
    let center = NotificationCenter.default
    let deliver = { [weak self] in
      guard let self, self.lock.withLock({ self.observers[id] != nil }) else { return }
      listener()
    }
    lock.withLock {
      observers[id] = center.addObserver(
        forName: Notification.Name(peachMacAdaptiveNotificationName(hinge)), object: nil,
        queue: nil
      ) { _ in
        if Thread.isMainThread { deliver() }
        else { DispatchQueue.main.async { deliver() } }
      }
    }
    DispatchQueue.main.async { deliver() }
    return { [weak self] in
      guard let self, let observer = self.lock.withLock({ self.observers.removeValue(forKey: id) })
      else { return }
      center.removeObserver(observer)
    }
  }
}
