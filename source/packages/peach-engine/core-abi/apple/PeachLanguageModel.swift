import Foundation
import FoundationModels

@objc(PeachLanguageModel)
final class PeachLanguageModel: NSObject {
  @objc static func status() -> String {
    guard #available(iOS 26.0, macOS 26.0, *) else { return "unsupported" }
    switch SystemLanguageModel.default.availability {
    case .available: return "available"
    case .unavailable(.deviceNotEligible): return "unsupported"
    case .unavailable(.appleIntelligenceNotEnabled): return "disabled"
    case .unavailable(.modelNotReady): return "model-not-ready"
    default: return "unavailable"
    }
  }

  @objc(generate:instructions:completion:)
  static func generate(
    _ prompt: String,
    instructions: String,
    completion: @escaping (String?, String?) -> Void
  ) {
    let availability = status()
    guard #available(iOS 26.0, macOS 26.0, *), availability == "available" else {
      completion(nil, "The on-device language model is \(availability).")
      return
    }
    Task { @MainActor in
      do {
        let session = instructions.isEmpty
          ? LanguageModelSession()
          : LanguageModelSession(instructions: instructions)
        let response = try await session.respond(to: prompt)
        completion(response.content, nil)
      } catch {
        completion(nil, error.localizedDescription)
      }
    }
  }
}
