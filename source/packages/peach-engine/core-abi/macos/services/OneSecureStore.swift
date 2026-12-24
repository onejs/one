import Foundation
import NitroModules

// isolates One.SecureStore into <appHome>/one-secure-store.json whenever
// --peach-app-home (or PEACH_APP_HOME) is set, keeping frozen replays and
// tests off the host macOS login Keychain while leaving normal interactive
// launches on HybridOneSecureStore untouched.
final class HybridMacOneSecureStore: HybridOneSecureStoreSpec {
  private static let defaultService = "One.SecureStore"
  private let lock = NSLock()
  // a hosted app's entries sit in its own container, beside its files
  private let isolatedFileURL: URL? = OneMacIsolatedAppHome().map { home in
    (OneMacHostedAppIdentifier().map { OneMacBundleDirectory(.applicationSupportDirectory, $0) } ?? home)
      .appendingPathComponent("one-secure-store.json")
  }
  private lazy var keychain = HybridOneSecureStore()

  private static func storageKey(key: String, options: SecureStoreOptions) -> String {
    let service = options.keychainService ?? defaultService
    return service + "\u{0000}" + key
  }

  private func loadIsolated(from url: URL) -> [String: String] {
    guard let data = try? Data(contentsOf: url),
      let decoded = try? JSONDecoder().decode([String: String].self, from: data)
    else {
      return [:]
    }
    return decoded
  }

  private func saveIsolated(_ map: [String: String], to url: URL) throws {
    try FileManager.default.createDirectory(
      at: url.deletingLastPathComponent(),
      withIntermediateDirectories: true
    )
    let data = try JSONEncoder().encode(map)
    try data.write(to: url, options: .atomic)
  }

  private func readIsolated(url: URL, key: String, options: SecureStoreOptions) -> String? {
    lock.lock()
    defer { lock.unlock() }
    return loadIsolated(from: url)[Self.storageKey(key: key, options: options)]
  }

  private func writeIsolated(
    url: URL,
    key: String,
    value: String,
    options: SecureStoreOptions
  ) throws {
    lock.lock()
    defer { lock.unlock() }
    var map = loadIsolated(from: url)
    map[Self.storageKey(key: key, options: options)] = value
    try saveIsolated(map, to: url)
  }

  private func removeIsolated(url: URL, key: String, options: SecureStoreOptions) throws {
    lock.lock()
    defer { lock.unlock() }
    var map = loadIsolated(from: url)
    let composite = Self.storageKey(key: key, options: options)
    guard map.removeValue(forKey: composite) != nil else { return }
    try saveIsolated(map, to: url)
  }

  func getItem(key: String, options: SecureStoreOptions) throws -> Promise<String?> {
    if let url = isolatedFileURL {
      return Promise.resolved(withResult: readIsolated(url: url, key: key, options: options))
    }
    return try keychain.getItem(key: key, options: options)
  }

  func setItem(key: String, value: String, options: SecureStoreOptions) throws -> Promise<Void> {
    if let url = isolatedFileURL {
      try writeIsolated(url: url, key: key, value: value, options: options)
      return Promise.resolved(withResult: ())
    }
    return try keychain.setItem(key: key, value: value, options: options)
  }

  func deleteItem(key: String, options: SecureStoreOptions) throws -> Promise<Void> {
    if let url = isolatedFileURL {
      try removeIsolated(url: url, key: key, options: options)
      return Promise.resolved(withResult: ())
    }
    return try keychain.deleteItem(key: key, options: options)
  }

  func getItemSync(key: String, options: SecureStoreOptions) throws -> String? {
    if let url = isolatedFileURL {
      return readIsolated(url: url, key: key, options: options)
    }
    return try keychain.getItemSync(key: key, options: options)
  }

  func setItemSync(key: String, value: String, options: SecureStoreOptions) throws {
    if let url = isolatedFileURL {
      try writeIsolated(url: url, key: key, value: value, options: options)
      return
    }
    try keychain.setItemSync(key: key, value: value, options: options)
  }

  func deleteItemSync(key: String, options: SecureStoreOptions) throws {
    if let url = isolatedFileURL {
      try removeIsolated(url: url, key: key, options: options)
      return
    }
    try keychain.deleteItemSync(key: key, options: options)
  }
}
