import NitroModules
import UIKit

// fire-and-forget tactile feedback, the ios half of One.Haptics. UIFeedbackGenerator
// is main-thread only. a call from main-thread JS fires in place: hopping to the next
// main-queue turn played a tap's haptic only after the render that same tap started.
// one retained generator per style; each call prepares then fires so gesture-threshold
// rates stay responsive. soft/rigid need ios 13+ and the floor is 17, so no gating.
final class HybridOneHaptics: HybridOneHapticsSpec {
  @MainActor private static let selectionGenerator = UISelectionFeedbackGenerator()
  @MainActor private static let lightGenerator = UIImpactFeedbackGenerator(style: .light)
  @MainActor private static let mediumGenerator = UIImpactFeedbackGenerator(style: .medium)
  @MainActor private static let heavyGenerator = UIImpactFeedbackGenerator(style: .heavy)
  @MainActor private static let softGenerator = UIImpactFeedbackGenerator(style: .soft)
  @MainActor private static let rigidGenerator = UIImpactFeedbackGenerator(style: .rigid)
  @MainActor private static let notificationGenerator = UINotificationFeedbackGenerator()

  #if targetEnvironment(simulator)
  private static let testSession = ProcessInfo.processInfo.environment["ONE_SIMULATOR_TEST_URL"] != nil

  private static func recordTestHaptic(_ kind: String) {
    if testSession {
      NotificationCenter.default.post(name: Notification.Name("PeachSimulatorTestHaptic"), object: kind)
    }
  }
  #endif

  private static func onMain(_ body: @escaping @MainActor () -> Void) {
    if Thread.isMainThread {
      MainActor.assumeIsolated(body)
    } else {
      DispatchQueue.main.async { body() }
    }
  }

  func selection() throws {
    Self.onMain {
      Self.selectionGenerator.prepare()
      Self.selectionGenerator.selectionChanged()
      #if targetEnvironment(simulator)
      Self.recordTestHaptic("selection")
      #endif
    }
  }

  func impact(style: HapticImpact) throws {
    Self.onMain {
      let generator: UIImpactFeedbackGenerator
      switch style {
      case .light: generator = Self.lightGenerator
      case .medium: generator = Self.mediumGenerator
      case .heavy: generator = Self.heavyGenerator
      case .soft: generator = Self.softGenerator
      case .rigid: generator = Self.rigidGenerator
      }
      generator.prepare()
      generator.impactOccurred()
      #if targetEnvironment(simulator)
      Self.recordTestHaptic("impact")
      #endif
    }
  }

  // android-only feedback: expo-haptics returns without effect off android,
  // so ios validates at the js boundary and does nothing here.
  func performAndroidHaptics(type: AndroidHaptic) throws {}

  func notification(type: HapticNotification) throws {
    Self.onMain {
      let feedbackType: UINotificationFeedbackGenerator.FeedbackType
      switch type {
      case .success: feedbackType = .success
      case .warning: feedbackType = .warning
      case .error: feedbackType = .error
      }
      Self.notificationGenerator.prepare()
      Self.notificationGenerator.notificationOccurred(feedbackType)
      #if targetEnvironment(simulator)
      Self.recordTestHaptic("notification")
      #endif
    }
  }
}
