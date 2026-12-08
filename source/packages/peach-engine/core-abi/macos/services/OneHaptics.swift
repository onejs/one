import NitroModules
import AppKit

final class HybridOneHaptics: HybridOneHapticsSpec {
  func selection() throws {
    DispatchQueue.main.async {
      NSHapticFeedbackManager.defaultPerformer.perform(.alignment, performanceTime: .default)
    }
  }

  func impact(style: HapticImpact) throws {
    DispatchQueue.main.async {
      let pattern: NSHapticFeedbackManager.FeedbackPattern =
        style == .heavy || style == .rigid ? .levelChange : .generic
      NSHapticFeedbackManager.defaultPerformer.perform(pattern, performanceTime: .default)
    }
  }

  func performAndroidHaptics(type: AndroidHaptic) throws {}

  func notification(type: HapticNotification) throws {
    DispatchQueue.main.async {
      let pattern: NSHapticFeedbackManager.FeedbackPattern =
        type == .success ? .alignment : .generic
      NSHapticFeedbackManager.defaultPerformer.perform(pattern, performanceTime: .default)
    }
  }
}
