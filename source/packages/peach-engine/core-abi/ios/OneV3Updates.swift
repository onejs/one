import CryptoKit
import Foundation
import NitroModules

@objc(OneV3Updates)
final class OneUpdatesLauncher: NSObject {
  private struct Manifest: Decodable {
    struct Asset: Decodable {
      let path: String
      let hash: String
      let url: String

      func isContentAddressed(suffix: String) -> Bool {
        hash.utf8.count == 43 && hash.utf8.allSatisfy({
          (65...90).contains($0) || (97...122).contains($0) ||
            (48...57).contains($0) || $0 == 45 || $0 == 95
        }) && url == "assets/\(hash).\(suffix)"
      }
    }

    let id: String
    let createdAt: String
    let runtimeVersion: String
    let bundleIdentifier: String
    struct Modules: Decodable {
      let contract: String
      let asset: Asset
    }

    let format: String
    let launchAsset: Asset
    let modules: Modules?
    let assets: [Asset]
  }

  private struct Record: Codable {
    let manifest: Data
    let signature: Data
    var proven = false
  }

  private struct State: Codable {
    var records: [String: Record] = [:]
    var failed: [String: Date] = [:]
    var launching: String?
  }

  private struct Config {
    let manifestURL: URL
    let version: String
    let bundleIdentifier: String
    let publicKey: Curve25519.Signing.PublicKey
    let embeddedId: String
    let embeddedDate: Date
    let embeddedCreatedAt: String
    let moduleContract: String?
  }

  private enum UpdateError: LocalizedError {
    case manifest
    case contents
    case response(Int)

    var errorDescription: String? {
      switch self {
      case .manifest: return "Invalid update manifest or signature."
      case .contents: return "Invalid update source or content hash."
      case .response(let status): return "Update server returned HTTP \(status)."
      }
    }
  }

  private static let dates: ISO8601DateFormatter = {
    let result = ISO8601DateFormatter()
    result.formatOptions = [.withInternetDateTime, .withFractionalSeconds]
    return result
  }()
  private static let config: Config? = {
    let bundle = Bundle.main
    guard
      let address = bundle.object(forInfoDictionaryKey: "OneUpdatesURL") as? String,
      let base = URL(string: address),
      let version = bundle.object(forInfoDictionaryKey: "OneUpdatesRuntimeVersion") as? String,
      let bundleIdentifier = bundle.bundleIdentifier,
      let encodedKey = bundle.object(forInfoDictionaryKey: "OneUpdatesPublicKey") as? String,
      let key = Data(base64Encoded: encodedKey),
      let publicKey = try? Curve25519.Signing.PublicKey(rawRepresentation: key),
      let embeddedId = bundle.object(forInfoDictionaryKey: "OneUpdatesEmbeddedId") as? String,
      let createdAt = bundle.object(forInfoDictionaryKey: "OneUpdatesEmbeddedCreatedAt") as? String,
      let date = dates.date(from: createdAt)
    else { return nil }
    return Config(
      manifestURL: base.appendingPathComponent("ios").appendingPathComponent(version)
        .appendingPathComponent("manifest.json"),
      version: version, bundleIdentifier: bundleIdentifier, publicKey: publicKey,
      embeddedId: embeddedId, embeddedDate: date, embeddedCreatedAt: createdAt,
      moduleContract: bundle.object(forInfoDictionaryKey: "OneUpdatesModuleContract") as? String
    )
  }()
  // an update made against this binary's compiled modules carries only the
  // changed ones, which run as source over the compiled app
  private static func moduleAsset(_ manifest: Manifest, _ config: Config) -> Manifest.Asset? {
    guard let contract = config.moduleContract, let modules = manifest.modules,
      modules.contract == contract else { return nil }
    return modules.asset
  }

  private static func usesModules(_ manifest: Manifest) -> Bool {
    config.flatMap { moduleAsset(manifest, $0) } != nil
  }

  private static func launchAsset(_ manifest: Manifest, _ config: Config) -> Manifest.Asset {
    moduleAsset(manifest, config) ?? manifest.launchAsset
  }
  private static let directory = URL.applicationSupportDirectory.appendingPathComponent(
    "one-v3-updates", isDirectory: true
  )
  private static let stateURL = directory.appendingPathComponent("state.json")
  private static let session = URLSession(configuration: .ephemeral)
  private static var state = State()
  private static var running: Manifest?
  private static var runningJson: String?
  private static var selected = false
  private static var generation = 0
  private static var pending: Promise<OneUpdatesFetchResult>?
  private static var listeners: [UUID: (String?) -> Void] = [:]

  static var isEnabled: Bool { config != nil }
  static var runtimeVersion: String? { config?.version }
  static func currentUpdateId() -> String? { running?.id ?? config?.embeddedId }
  static func currentCreatedAt() -> String? { running?.createdAt ?? config?.embeddedCreatedAt }
  static func currentManifestJson() -> String? { runningJson }
  @objc static func hasModuleSource() -> Bool { running.map(usesModules) ?? false }

  private static let embeddedDOMAssetLocation: (selection: String, root: URL)? = {
    guard let root = Bundle.main.resourceURL,
      let data = try? Data(contentsOf: root.appendingPathComponent("one-dom/manifest.json")),
      let manifest = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
      let buildId = manifest["buildId"] as? String, isPlainName(buildId)
    else { return nil }
    return ("embedded-" + buildId, root)
  }()

  static func currentDOMAssetLocation() -> (selection: String, root: URL)? {
    guard let running, !usesModules(running) else { return embeddedDOMAssetLocation }
    guard running.assets.contains(where: { $0.path == "one-dom/manifest.json" }) else { return nil }
    return ("update-" + running.id, assetRoot(running.id))
  }

  private static func isPlainName(_ name: String) -> Bool {
    !name.isEmpty && name != "." && name != ".." &&
      name.utf8.allSatisfy {
        (65...90).contains($0) || (97...122).contains($0) || (48...57).contains($0) ||
          $0 == 45 || $0 == 46 || $0 == 95
      }
  }

  private static func hash(_ data: Data) -> String {
    Data(SHA256.hash(data: data)).base64EncodedString()
      .replacingOccurrences(of: "+", with: "-")
      .replacingOccurrences(of: "/", with: "_")
      .replacingOccurrences(of: "=", with: "")
  }

  private static func containsNull(_ data: Data) -> Bool {
    data.withUnsafeBytes { buffer in
      guard let base = buffer.baseAddress else { return false }
      return memchr(base, 0, buffer.count) != nil
    }
  }

  private static func parse(_ data: Data, _ config: Config) throws -> Manifest {
    let manifest = try JSONDecoder().decode(Manifest.self, from: data)
    guard
      manifest.format == "one-ios-source-v1", manifest.bundleIdentifier == config.bundleIdentifier,
      manifest.modules.map({ $0.asset.path == "modules.js" && $0.asset.isContentAddressed(suffix: "js") }) ?? true,
      UUID(uuidString: manifest.id)?.uuidString.lowercased() == manifest.id,
      dates.date(from: manifest.createdAt) != nil,
      manifest.launchAsset.path == "app.js", manifest.launchAsset.isContentAddressed(suffix: "js"),
      Set(manifest.assets.map(\.path)).count == manifest.assets.count,
      manifest.assets.isEmpty || manifest.assets.contains(where: { $0.path == "one-dom/manifest.json" }),
      manifest.assets.allSatisfy({ asset in
        let components = asset.path.split(separator: "/", omittingEmptySubsequences: false)
        return components.count > 1 && components.first == "one-dom" &&
          components.allSatisfy { isPlainName(String($0)) } && asset.isContentAddressed(suffix: "asset")
      })
    else { throw UpdateError.manifest }
    return manifest
  }

  private static func manifest(_ record: Record, _ config: Config) throws -> Manifest {
    guard config.publicKey.isValidSignature(record.signature, for: record.manifest)
    else { throw UpdateError.manifest }
    return try parse(record.manifest, config)
  }

  private static func bundleURL(_ id: String) -> URL {
    directory.appendingPathComponent(id + ".js")
  }

  private static func assetRoot(_ id: String) -> URL {
    directory.appendingPathComponent(id, isDirectory: true)
  }

  private static func source(_ manifest: Manifest) -> String? {
    guard let bytes = try? Data(contentsOf: bundleURL(manifest.id), options: .mappedIfSafe),
      let config, hash(bytes) == launchAsset(manifest, config).hash, !containsNull(bytes)
    else { return nil }
    return String(data: bytes, encoding: .utf8)
  }

  private static func save(_ newState: State) throws {
    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
    try JSONEncoder().encode(newState).write(to: stateURL, options: .atomic)
    state = newState
  }

  private static func candidates(_ config: Config) -> [(manifest: Manifest, date: Date)] {
    state.records.compactMap { id, record in
      guard
        state.failed[id] == nil, let manifest = try? manifest(record, config),
        manifest.id == id, manifest.runtimeVersion == config.version,
        let date = dates.date(from: manifest.createdAt), date > config.embeddedDate
      else { return nil }
      return (manifest, date)
    }.sorted { lhs, rhs in
      lhs.date == rhs.date ? lhs.manifest.id > rhs.manifest.id : lhs.date > rhs.date
    }
  }

  @objc static func resetForReload() {
    generation += 1
    selected = false
    running = nil
    runningJson = nil
    pending = nil
    listeners.removeAll()
  }

  @objc static func sourceForLaunch() -> String? {
    sourceForLaunch(headless: false)
  }

  @objc(sourceForLaunchHeadless:)
  static func sourceForLaunch(headless: Bool) -> String? {
    guard let config, !selected else { return nil }
    selected = true
    if let data = try? Data(contentsOf: stateURL),
       let saved = try? JSONDecoder().decode(State.self, from: data) {
      state = saved
      state.records = saved.records.filter { UUID(uuidString: $0.key)?.uuidString.lowercased() == $0.key }
    }
    var next = state
    next.failed = next.failed.filter { $0.value > config.embeddedDate }
    if let id = state.launching {
      if let record = state.records[id], !record.proven,
        let manifest = try? manifest(record, config), let date = dates.date(from: manifest.createdAt) {
        next.failed[id] = date
      }
    }
    next.launching = nil
    do {
      if state.launching != nil { try save(next) }
      let available = candidates(config)
      for candidate in available {
        let id = candidate.manifest.id
        guard let record = state.records[id] else { continue }
        // Only a rendered route can confirm a trial. Leave it staged when
        // this process may exit without ever attaching a scene.
        if headless && !record.proven { continue }
        let modules = usesModules(candidate.manifest)
        // a module update launches the compiled app, which loads the source itself
        let source = modules ? nil : source(candidate.manifest)
        guard
          modules || source != nil,
          modules || candidate.manifest.assets.allSatisfy({ asset in
            guard let bytes = try? Data(
              contentsOf: assetRoot(id).appendingPathComponent(asset.path), options: .mappedIfSafe
            ) else { return false }
            return hash(bytes) == asset.hash
          })
        else {
          next.failed[id] = candidate.date
          continue
        }
        if !record.proven { next.launching = id }
        try save(next)
        running = candidate.manifest
        runningJson = String(decoding: record.manifest, as: UTF8.self)
        if record.proven { try? reap(config) }
        return source
      }
      if !next.records.isEmpty { try save(next) }
      try? reap(config)
    } catch {
      NSLog("One updates could not record a safe launch: %@", error.localizedDescription)
    }
    return nil
  }

  @objc static func sourceForModules() -> String? {
    guard let running, usesModules(running) else { return nil }
    guard let source = source(running) else {
      moduleUpdateFailed()
      return nil
    }
    return source
  }

  @objc static func moduleUpdateFailed() {
    guard let config, let running, usesModules(running),
      let date = dates.date(from: running.createdAt) else { return }
    var next = state
    next.failed[running.id] = date
    if next.launching == running.id { next.launching = nil }
    self.running = nil
    runningJson = nil
    do {
      try save(next)
      try reap(config)
    } catch {
      NSLog("One updates could not record a failed module update: %@", error.localizedDescription)
    }
  }

  private static func selectedDate(_ config: Config) -> Date {
    running.flatMap { dates.date(from: $0.createdAt) } ?? config.embeddedDate
  }

  private static func reap(_ config: Config) throws {
    var keep = Set<String>()
    if let running { keep.insert(running.id) }
    let currentDate = selectedDate(config)
    var staged = false
    var previous = false
    for (manifest, date) in candidates(config) {
      if date > currentDate && !staged {
        staged = true
        keep.insert(manifest.id)
      }
      if (running == nil || date < currentDate) && state.records[manifest.id]?.proven == true &&
        !previous {
        previous = true
        keep.insert(manifest.id)
      }
    }
    var next = state
    next.records = next.records.filter { keep.contains($0.key) }
    let removed = Set(state.records.keys).subtracting(keep)
    if removed.isEmpty { return }
    try save(next)
    for id in removed {
      try? FileManager.default.removeItem(at: bundleURL(id))
      try? FileManager.default.removeItem(at: assetRoot(id))
    }
  }

  @objc static func markLaunchSuccessful() {
    guard let config, let id = running?.id, state.launching == id else { return }
    var next = state
    next.records[id]?.proven = true
    next.launching = nil
    do {
      try save(next)
      try reap(config)
    } catch {
      NSLog("One updates could not record launch success: %@", error.localizedDescription)
    }
  }

  static func currentStagedJson() -> String? {
    guard let config,
      let candidate = candidates(config).first(where: {
        $0.date > selectedDate(config)
      }),
      let record = state.records[candidate.manifest.id]
    else { return nil }
    return String(decoding: record.manifest, as: UTF8.self)
  }

  static func addStagedListener(_ listener: @escaping (String?) -> Void) -> () -> Void {
    let id = UUID()
    listeners[id] = listener
    return { _ = listeners.removeValue(forKey: id) }
  }

  private static func download(_ url: URL, limit: Int, allowMissing: Bool = false) async throws -> Data? {
    let (file, response) = try await session.download(from: url)
    defer { try? FileManager.default.removeItem(at: file) }
    let status = (response as? HTTPURLResponse)?.statusCode ?? 0
    if status == 404 && allowMissing { return nil }
    guard status == 200 else { throw UpdateError.response(status) }
    let size = try file.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
    guard size > 0, size <= limit else { throw UpdateError.contents }
    return try Data(contentsOf: file, options: .mappedIfSafe)
  }

  private static func available(_ config: Config) async throws -> (Manifest, Record)? {
    let base = config.manifestURL.deletingLastPathComponent()
    guard let bytes = try await download(config.manifestURL, limit: 256 * 1024, allowMissing: true),
      let signature = try await download(
        base.appendingPathComponent("assets/\(hash(bytes)).sig"), limit: 64
      )
    else { return nil }
    let record = Record(manifest: bytes, signature: signature)
    let manifest = try manifest(record, config)
    let minimum = max(config.embeddedDate, candidates(config).first?.date ?? config.embeddedDate)
    guard
      manifest.runtimeVersion == config.version, state.records[manifest.id] == nil,
      state.failed[manifest.id] == nil,
      let date = dates.date(from: manifest.createdAt),
      date > minimum
    else { return nil }
    return (manifest, record)
  }

  static func check() -> Promise<OneUpdatesCheckResult> {
    Promise.async { @MainActor in
      guard let config else { throw oneNativeError("E_UPDATES_DISABLED", "Updates are disabled.") }
      do {
        guard let (_, record) = try await available(config)
        else { return OneUpdatesCheckResult(type: .none, manifestJson: nil) }
        return OneUpdatesCheckResult(type: .available, manifestJson: String(decoding: record.manifest, as: UTF8.self))
      } catch {
        throw oneNativeError("E_UPDATES_CHECK", error.localizedDescription)
      }
    }
  }

  @concurrent
  private static func stage(_ manifest: Manifest, _ config: Config, in staging: URL) async throws {
    let base = config.manifestURL.deletingLastPathComponent()
    let launch = launchAsset(manifest, config)
    guard
      let bytes = try await download(base.appendingPathComponent(launch.url), limit: 128 * 1024 * 1024),
      hash(bytes) == launch.hash, !containsNull(bytes),
      String(data: bytes, encoding: .utf8) != nil
    else { throw UpdateError.contents }
    let files = FileManager.default
    let source = staging.appendingPathComponent("app.js")
    let assets = staging.appendingPathComponent("assets", isDirectory: true)
    try files.createDirectory(at: staging, withIntermediateDirectories: true)
    try bytes.write(to: source)
    var remaining = 128 * 1024 * 1024
    // a module update uses the DOM components the binary embeds
    for asset in moduleAsset(manifest, config) == nil ? manifest.assets : [] {
      guard let contents = try await download(base.appendingPathComponent(asset.url), limit: remaining),
        hash(contents) == asset.hash else { throw UpdateError.contents }
      remaining -= contents.count
      let target = assets.appendingPathComponent(asset.path)
      try files.createDirectory(at: target.deletingLastPathComponent(), withIntermediateDirectories: true)
      try contents.write(to: target)
    }
  }

  @concurrent
  private static func discardStaging(_ staging: URL) async {
    try? FileManager.default.removeItem(at: staging)
  }

  static func fetch() -> Promise<OneUpdatesFetchResult> {
    if let pending { return pending }
    let requestGeneration = generation
    let result: Promise<OneUpdatesFetchResult> = Promise.async { @MainActor in
      defer { if generation == requestGeneration { pending = nil } }
      guard let config else { throw oneNativeError("E_UPDATES_DISABLED", "Updates are disabled.") }
      do {
        guard let (manifest, record) = try await available(config)
        else { return OneUpdatesFetchResult(type: .none, manifestJson: nil) }
        let staging = directory.appendingPathComponent(UUID().uuidString, isDirectory: true)
        let files = FileManager.default
        do {
          try await stage(manifest, config, in: staging)
          guard generation == requestGeneration else { throw CancellationError() }
          let source = staging.appendingPathComponent("app.js")
          let stagedAssets = staging.appendingPathComponent("assets", isDirectory: true)
          let file = bundleURL(manifest.id)
          let assets = assetRoot(manifest.id)
          do {
            if files.fileExists(atPath: assets.path) { try files.removeItem(at: assets) }
            if files.fileExists(atPath: stagedAssets.path) { try files.moveItem(at: stagedAssets, to: assets) }
            if files.fileExists(atPath: file.path) { try files.removeItem(at: file) }
            try files.moveItem(at: source, to: file)
            var next = state
            next.records[manifest.id] = record
            try save(next)
          } catch {
            try? files.removeItem(at: file)
            try? files.removeItem(at: assets)
            throw error
          }
        } catch {
          await discardStaging(staging)
          throw error
        }
        try? files.removeItem(at: staging)
        try? reap(config)
        let json = String(decoding: record.manifest, as: UTF8.self)
        for listener in Array(listeners.values) { listener(json) }
        return OneUpdatesFetchResult(type: .fetched, manifestJson: json)
      } catch {
        throw oneNativeError("E_UPDATES_FETCH", error.localizedDescription)
      }
    }
    pending = result
    return result
  }

  static func reload() -> Promise<Void> {
    Promise.async { @MainActor in
      guard isEnabled || Bundle.main.object(forInfoDictionaryKey: "PeachBundleURL") != nil else {
        throw oneNativeError("E_UPDATES_DISABLED", "Updates are disabled.")
      }
      NotificationCenter.default.post(
        name: Notification.Name("RCTTriggerReloadCommandNotification"), object: nil
      )
    }
  }
}
