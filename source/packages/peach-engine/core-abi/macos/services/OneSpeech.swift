import NitroModules

final class HybridMacOneSpeech: HybridOneSpeechSpec {
  private let service = OneAppleSpeech()

  func isAvailable() throws -> Bool { service.isAvailable() }

  func getPermissions() throws -> Promise<SpeechPermissionResponse> {
    Promise.resolved(withResult: OneAppleSpeech.permissionResponse())
  }

  func requestPermissions() throws -> Promise<SpeechPermissionResponse> {
    let promise = Promise<SpeechPermissionResponse>()
    service.requestPermissions { permission, error in
      if let permission {
        promise.resolve(withResult: permission)
      } else {
        promise.reject(withError: oneNativeError(
          "E_SPEECH_FAILED", error ?? "Dictation authorization failed."))
      }
    }
    return promise
  }

  func start(options: SpeechStartOptions, onEvent: @escaping (SpeechEvent) -> Void) throws {
    service.start(options: options, onEvent: onEvent)
  }

  func stop() throws { service.stop() }
  func abort() throws { service.abort() }
}
