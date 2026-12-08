import Foundation

@MainActor public protocol PeachModule {
  init()
}

// apart from OneSwiftPackage.swift, so a service that dispatches to native sources
// compiles without a second copy of its C registration entry
@MainActor public protocol OneNativeSourceDispatch: AnyObject {
  init()
  var contractHash: String { get }
  func call(_ module: String, _ method: String, _ argsJson: String) async throws -> String
}

@MainActor private var packageLoads: [String: Task<Bool, Never>] = [:]

@MainActor @usableFromInline
func oneNativeSourceClass(_ className: String, package: String) async -> AnyClass? {
  if let linked: AnyClass = NSClassFromString(className) { return linked }
  if let load = packageLoads[package] {
    guard await load.value else { return nil }
    return NSClassFromString(className)
  }
  guard !package.isEmpty,
    package.rangeOfCharacter(from: CharacterSet(charactersIn: "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_").inverted) == nil,
    let frameworks = Bundle.main.privateFrameworksURL
  else { return nil }
  let name = "OneSwiftPackage_\(package)"
  let path = frameworks.appendingPathComponent("\(name).framework/\(name)", isDirectory: false).path
  let load = Task.detached(priority: .userInitiated) {
    dlopen(path, RTLD_NOW | RTLD_LOCAL) != nil
  }
  packageLoads[package] = load
  guard await load.value else {
    packageLoads[package] = nil
    return nil
  }
  return NSClassFromString(className)
}
