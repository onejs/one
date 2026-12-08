import AppKit
import SwiftUI

@MainActor private final class SwiftContentModel: ObservableObject {
  @Published var view = AnyView(EmptyView())
  @Published var fill = false
}

private struct SwiftContent: View {
  @ObservedObject var model: SwiftContentModel

  var body: some View {
    model.view.frame(maxWidth: model.fill ? .infinity : nil, maxHeight: model.fill ? .infinity : nil)
  }
}

@objc(PeachMacSwiftHostView)
@MainActor final class PeachMacSwiftHostView: NSView {
  private struct ViewKey: Equatable {
    let package: String
    let name: String
    let hash: String
  }

  private let model: SwiftContentModel
  private let hosting: NSHostingView<SwiftContent>
  private var key: ViewKey?
  private var dispatch: OneNativeSourceViewDispatch?
  private var document: String?
  private var held: AnyObject?

  @objc var onEvent: ((String, String) -> Void)?

  override init(frame: NSRect) {
    let model = SwiftContentModel()
    self.model = model
    hosting = NSHostingView(rootView: SwiftContent(model: model))
    super.init(frame: frame)
    hosting.frame = bounds
    hosting.autoresizingMask = [.width, .height]
    addSubview(hosting)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  override var fittingSize: NSSize { hosting.fittingSize }

  @objc(configureWithPackage:view:contractHash:props:fill:)
  func configure(package: String, view: String, contractHash: String, props: String, fill: Bool) {
    let next = ViewKey(package: package, name: view, hash: contractHash)
    if key != next {
      key = next
      dispatch = nil
      document = nil
      held = nil
    }
    if model.fill != fill { model.fill = fill }
    guard document != props else { return }
    document = props
    if dispatch == nil {
      let type = NSClassFromString("OneNativeSourceViews_\(package)") as? OneNativeSourceViewDispatch.Type
      dispatch = type?.init()
    }
    guard let dispatch else {
      showError("Swift view \(package).\(view) is not linked into this app")
      return
    }
    guard dispatch.contractHash == contractHash else {
      showError("Swift view \(package).\(view) changed. Rebuild the app.")
      return
    }
    do {
      guard let updated = try dispatch.updateView(held, view, props) else {
        document = nil
        onEvent?("$resync", "[]")
        return
      }
      held = updated
      model.view = try dispatch.buildView(updated, view) { [weak self] name, args in
        self?.onEvent?(name, args)
      }
    } catch {
      showError(error.localizedDescription)
    }
  }

  private func showError(_ message: String) {
    model.view = AnyView(Text(message).foregroundStyle(.red))
  }
}

@objc(PeachMacSwiftCommands)
@MainActor final class PeachMacSwiftCommands: NSObject {
  private static var dispatchers: [String: any OneNativeSourceDispatch] = [:]

  @objc(callWithModule:method:args:hash:completion:)
  static func call(
    module: String,
    method: String,
    args: String,
    hash: String,
    completion: @escaping (String?, String?) -> Void
  ) {
    guard let dot = module.firstIndex(of: "."), dot != module.startIndex else {
      completion(nil, "E_NATIVE_SOURCE: invalid module \(module)")
      return
    }
    let package = String(module[..<dot])
    let dispatcher: any OneNativeSourceDispatch
    if let registered = dispatchers[package] {
      dispatcher = registered
    } else {
      guard let type = NSClassFromString("OneNativeSource_\(package)") as? OneNativeSourceDispatch.Type else {
        completion(nil, "E_NATIVE_SOURCE: native module \(module) is not linked; rebuild the app")
        return
      }
      dispatcher = type.init()
      dispatchers[package] = dispatcher
    }
    guard dispatcher.contractHash == hash else {
      completion(nil, "E_NATIVE_SOURCE_REBUILD: native module \(module) changed; rebuild the app")
      return
    }
    Task { @MainActor in
      do {
        completion(try await dispatcher.call(module, method, args), nil)
      } catch {
        completion(nil, "E_NATIVE_SOURCE: \(module).\(method): \(error.localizedDescription)")
      }
    }
  }
}
