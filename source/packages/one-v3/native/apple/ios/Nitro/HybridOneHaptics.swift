import NitroModules
import UIKit

// fire-and-forget tactile feedback, the ios half of One.Haptics. UIFeedbackGenerator
// is main-thread only. a call from main-thread JS fires in place: hopping to the next
// main-queue turn played a tap's haptic only after the render that same tap started.
// one retained generator per style, fired without prepare(): right before a tick it cannot
// lower the latency, and it blocks the main thread while the haptic engine starts.
final class HybridOneHaptics: HybridOneHapticsSpec {
  @MainActor private static let selectionGenerator = UISelectionFeedbackGenerator()
  // keep all styles on one lazy code path. a dictionary can load hash witnesses mid-frame.
  @MainActor private static var impacts = [UIImpactFeedbackGenerator?](
    repeating: nil, count: UIImpactFeedbackGenerator.FeedbackStyle.rigid.rawValue + 1
  )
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
      Self.selectionGenerator.selectionChanged()
      #if targetEnvironment(simulator)
      Self.recordTestHaptic("selection")
      #endif
    }
  }

  func impact(style: HapticImpact) throws {
    Self.onMain {
      let feedback: UIImpactFeedbackGenerator.FeedbackStyle
      switch style {
      case .light: feedback = .light
      case .medium: feedback = .medium
      case .heavy: feedback = .heavy
      case .soft: feedback = .soft
      case .rigid: feedback = .rigid
      }
      let generator: UIImpactFeedbackGenerator
      if let cached = Self.impacts[feedback.rawValue] {
        generator = cached
      } else {
        generator = UIImpactFeedbackGenerator(style: feedback)
        Self.impacts[feedback.rawValue] = generator
      }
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
      Self.notificationGenerator.notificationOccurred(feedbackType)
      #if targetEnvironment(simulator)
      Self.recordTestHaptic("notification")
      #endif
    }
  }
}
