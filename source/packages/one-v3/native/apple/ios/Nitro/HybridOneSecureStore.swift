#if ONE_GROUP_BIOMETRICS
import Foundation
import LocalAuthentication
import NitroModules
import Security

// string key-value storage matching expo-secure-store's item api and its
// options, backed by the keychain: generic-password items keyed by account
// under the option's service (default One.SecureStore, so items written
// before options existed read back unchanged). an authenticated item lives
// under "<service>:auth" with a biometryCurrentSet access control, like
// expo's split; a read checks the plain service first, then the auth
// service, and a write removes the other mode's item. a missing key reads
// nil; deleting one resolves all the same and never prompts.
final class HybridOneSecureStore: HybridOneSecureStoreSpec {
  private static let defaultService = "One.SecureStore"
  private static let defaultAccessGroup =
    Bundle.main.object(forInfoDictionaryKey: "OneSecureStoreAccessGroup") as? String

  private static func service(options: SecureStoreOptions, authenticated: Bool) -> String {
    let base = options.keychainService ?? defaultService
    return authenticated ? base + ":auth" : base
  }

  private static func query(key: String, options: SecureStoreOptions, authenticated: Bool)
    -> [String: Any]
  {
    var query: [String: Any] = [
      kSecClass as String: kSecClassGenericPassword,
      kSecAttrService as String: service(options: options, authenticated: authenticated),
      kSecAttrAccount as String: key,
    ]
    if let accessGroup = options.accessGroup ?? defaultAccessGroup {
      query[kSecAttrAccessGroup as String] = accessGroup
    }
    return query
  }

  private static func expoQuery(key: String, options: SecureStoreOptions, suffix: String)
    -> [String: Any]
  {
    let encodedKey = Data(key.utf8)
    var result: [String: Any] = [
      kSecClass as String: kSecClassGenericPassword,
      kSecAttrService as String: (options.keychainService ?? "app") + suffix,
      kSecAttrAccount as String: encodedKey,
      kSecAttrGeneric as String: encodedKey,
    ]
    if let accessGroup = options.accessGroup ?? defaultAccessGroup {
      result[kSecAttrAccessGroup as String] = accessGroup
    }
    return result
  }

  private static func removeExpo(key: String, options: SecureStoreOptions) throws {
    for suffix in [":no-auth", ":auth", ""] {
      let status = SecItemDelete(expoQuery(key: key, options: options, suffix: suffix) as CFDictionary)
      if status != errSecSuccess && status != errSecItemNotFound {
        throw oneNativeError("E_SECURE_STORE_DELETE", "SecureStore: the old keychain item could not be removed (status \(status))")
      }
    }
  }

  private static func migrateExpo(key: String, options: SecureStoreOptions) throws -> String? {
    for suffix in [":no-auth", ":auth", ""] {
      var lookup = withPrompt(expoQuery(key: key, options: options, suffix: suffix), options: options)
      lookup[kSecReturnData as String] = true
      lookup[kSecReturnAttributes as String] = true
      lookup[kSecMatchLimit as String] = kSecMatchLimitOne
      var item: CFTypeRef?
      let status = SecItemCopyMatching(lookup as CFDictionary, &item)
      if status == errSecItemNotFound { continue }
      if status != errSecSuccess {
        throw oneNativeError("E_SECURE_STORE_GET", "SecureStore: the old keychain read failed (status \(status))")
      }
      guard let attributes = item as? [String: Any],
        let data = attributes[kSecValueData as String] as? Data,
        let value = String(data: data, encoding: .utf8)
      else {
        throw oneNativeError("E_SECURE_STORE_GET", "SecureStore: the old keychain value is not utf-8 text")
      }
      let control = attributes[kSecAttrAccessControl as String]
      let authenticated = suffix == ":auth"
      var addition = query(key: key, options: options, authenticated: authenticated)
      addition[kSecValueData as String] = data
      if let control {
        addition[kSecAttrAccessControl as String] = control
      } else if let accessibility = attributes[kSecAttrAccessible as String] {
        addition[kSecAttrAccessible as String] = accessibility
      } else {
        throw oneNativeError("E_SECURE_STORE_GET", "SecureStore: the old keychain item's accessibility is unavailable")
      }
      let oldService = (options.keychainService ?? "app") + suffix
      if oldService == service(options: options, authenticated: authenticated) {
        let updated = SecItemUpdate(
          withPrompt(expoQuery(key: key, options: options, suffix: suffix), options: options) as CFDictionary,
          [kSecAttrGeneric as String: Data()] as CFDictionary)
        if updated != errSecSuccess {
          throw oneNativeError("E_SECURE_STORE_SET", "SecureStore: the old keychain item could not be migrated (status \(updated))")
        }
        try removeExpo(key: key, options: options)
        return value
      }
      let added = SecItemAdd(addition as CFDictionary, nil)
      if added != errSecSuccess && added != errSecDuplicateItem {
        throw oneNativeError("E_SECURE_STORE_SET", "SecureStore: the old keychain item could not be migrated (status \(added))")
      }
      try removeExpo(key: key, options: options)
      if added == errSecDuplicateItem {
        return try fetch(key: key, options: options, authenticated: authenticated)
      }
      return value
    }
    return nil
  }

  private static func accessible(options: SecureStoreOptions) -> CFString {
    switch options.keychainAccessible {
    case .afterfirstunlock: return kSecAttrAccessibleAfterFirstUnlock
    case .afterfirstunlockthisdeviceonly: return kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
    case .always: return kSecAttrAccessibleAlways
    case .alwaysthisdeviceonly: return kSecAttrAccessibleAlwaysThisDeviceOnly
    case .whenpasscodesetthisdeviceonly: return kSecAttrAccessibleWhenPasscodeSetThisDeviceOnly
    case .whenunlockedthisdeviceonly: return kSecAttrAccessibleWhenUnlockedThisDeviceOnly
    case .whenunlocked, nil: return kSecAttrAccessibleWhenUnlocked
    }
  }

  // the authentication context carries the prompt; without a custom prompt
  // no context is attached and the system wording stands.
  private static func withPrompt(_ query: [String: Any], options: SecureStoreOptions)
    -> [String: Any]
  {
    guard let prompt = options.authenticationPrompt else { return query }
    var next = query
    let context = LAContext()
    context.localizedReason = prompt
    next[kSecUseAuthenticationContext as String] = context
    return next
  }

  private static func fetch(key: String, options: SecureStoreOptions, authenticated: Bool) throws
    -> String?
  {
    var lookup = withPrompt(query(key: key, options: options, authenticated: authenticated), options: options)
    lookup[kSecReturnData as String] = true
    lookup[kSecReturnAttributes as String] = true
    lookup[kSecMatchLimit as String] = kSecMatchLimitOne
    var item: CFTypeRef?
    let status = SecItemCopyMatching(lookup as CFDictionary, &item)
    if status == errSecItemNotFound {
      return nil
    }
    if status != errSecSuccess {
      throw oneNativeError(
        "E_SECURE_STORE_GET", "SecureStore.getItem: the keychain read failed (status \(status))")
    }
    guard let attributes = item as? [String: Any],
      let data = attributes[kSecValueData as String] as? Data,
      let value = String(data: data, encoding: .utf8)
    else {
      throw oneNativeError(
        "E_SECURE_STORE_GET", "SecureStore.getItem: the stored value is not utf-8 text")
    }
    if options.keychainService != nil,
      attributes[kSecAttrGeneric as String] as? Data == Data(key.utf8)
    {
      return nil
    }
    return value
  }

  private static func read(key: String, options: SecureStoreOptions) throws -> String? {
    if let value = try fetch(key: key, options: options, authenticated: false) {
      return value
    }
    if let value = try fetch(key: key, options: options, authenticated: true) {
      return value
    }
    return try migrateExpo(key: key, options: options)
  }

  private static func write(key: String, value: String, options: SecureStoreOptions) throws {
    guard let data = value.data(using: .utf8) else {
      throw oneNativeError(
        "E_SECURE_STORE_SET", "SecureStore.setItem: the value is not utf-8 text")
    }
    let authenticated = options.requireAuthentication ?? false
    let target = query(key: key, options: options, authenticated: authenticated)
    let status = SecItemUpdate(
      withPrompt(target, options: options) as CFDictionary,
      [kSecValueData as String: data, kSecAttrGeneric as String: Data()] as CFDictionary)
    if status == errSecSuccess {
      removeOther(key: key, options: options, authenticated: authenticated)
      try removeExpo(key: key, options: options)
      return
    }
    if status != errSecItemNotFound {
      throw oneNativeError(
        "E_SECURE_STORE_SET", "SecureStore.setItem: the keychain write failed (status \(status))")
    }
    var addition = target
    addition[kSecValueData as String] = data
    if authenticated {
      var error: Unmanaged<CFError>?
      guard
        let control = SecAccessControlCreateWithFlags(
          kCFAllocatorDefault, accessible(options: options), .biometryCurrentSet, &error)
      else {
        throw oneNativeError(
          "E_SECURE_STORE_SET",
          "SecureStore.setItem: the authentication access control could not be created")
      }
      addition[kSecAttrAccessControl as String] = control
    } else {
      addition[kSecAttrAccessible as String] = accessible(options: options)
    }
    let added = SecItemAdd(addition as CFDictionary, nil)
    if added != errSecSuccess {
      throw oneNativeError(
        "E_SECURE_STORE_SET", "SecureStore.setItem: the keychain write failed (status \(added))")
    }
    removeOther(key: key, options: options, authenticated: authenticated)
    try removeExpo(key: key, options: options)
  }

  // one value per key across the two modes: writing one mode clears the
  // other, so a later read can never return a stale mode's value.
  private static func removeOther(key: String, options: SecureStoreOptions, authenticated: Bool) {
    SecItemDelete(query(key: key, options: options, authenticated: !authenticated) as CFDictionary)
  }

  private static func remove(key: String, options: SecureStoreOptions) throws {
    for authenticated in [false, true] {
      let status = SecItemDelete(
        query(key: key, options: options, authenticated: authenticated) as CFDictionary)
      if status != errSecSuccess && status != errSecItemNotFound {
        throw oneNativeError(
          "E_SECURE_STORE_DELETE",
          "SecureStore.deleteItem: the keychain delete failed (status \(status))")
      }
    }
    try removeExpo(key: key, options: options)
  }

  // the async verbs leave the js thread: an authenticated item's keychain
  // call blocks until the user answers the biometric prompt.
  func getItem(key: String, options: SecureStoreOptions) throws -> Promise<String?> {
    return Promise.async { try Self.read(key: key, options: options) }
  }

  func setItem(key: String, value: String, options: SecureStoreOptions) throws -> Promise<Void> {
    return Promise.async { try Self.write(key: key, value: value, options: options) }
  }

  func deleteItem(key: String, options: SecureStoreOptions) throws -> Promise<Void> {
    return Promise.async { try Self.remove(key: key, options: options) }
  }

  func getItemSync(key: String, options: SecureStoreOptions) throws -> String? {
    return try Self.read(key: key, options: options)
  }

  func setItemSync(key: String, value: String, options: SecureStoreOptions) throws {
    try Self.write(key: key, value: value, options: options)
  }

  func deleteItemSync(key: String, options: SecureStoreOptions) throws {
    try Self.remove(key: key, options: options)
  }
}

#endif
