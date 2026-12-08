import NitroModules

final class HybridMacOneSpeechSynthesis: HybridOneSpeechSynthesisSpec {
  private let service = OneAppleSpeechSynthesis()
  var maxInputLength: Double { service.maxInputLength }

  func speak(utterance: SpeechSynthesisUtterance, onEvent: @escaping (SpeechSynthesisEvent) -> Void) throws {
    service.speak(utterance: utterance, onEvent: onEvent)
  }

  func stop() throws -> Promise<Void> { wrap { complete in service.stop { complete(()) } } }
  func pause() throws -> Promise<Void> { wrap { complete in service.pause { complete(()) } } }
  func resume() throws -> Promise<Void> { wrap { complete in service.resume { complete(()) } } }
  func isSpeaking() throws -> Promise<Bool> { wrap(service.isSpeaking) }
  func getAvailableVoices() throws -> Promise<[SpeechSynthesisVoice]> { wrap(service.getAvailableVoices) }

  private func wrap<Value>(_ perform: (@escaping (Value) -> Void) -> Void) -> Promise<Value> {
    let promise = Promise<Value>()
    perform { promise.resolve(withResult: $0) }
    return promise
  }
}
