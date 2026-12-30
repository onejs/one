import SwiftUI
import UIKit

@objcMembers public final class PeachLeafMeasure: NSObject {
  private weak var view: UIView?
  // one per set of unbounded axes: replacing a measuring root view would dirty the hosted tree
  private var controllers: [Int: UIHostingController<AnyView>] = [:]

  public init(view: UIView) {
    self.view = view
    super.init()
  }

  // an unbounded axis is yoga's max-content, which swiftui answers with the ideal size
  // of a nil proposal: a flexible view such as a text field takes any finite proposal,
  // the largest one included.
  public func size(width: Double, height: Double) -> CGSize {
    if let direct = (view as? OneNativeDirectMeasure)?.directSizeThatFits(
      CGSize(width: width, height: height)
    ) {
      return direct
    }
    let wide = width >= .greatestFiniteMagnitude
    let tall = height >= .greatestFiniteMagnitude
    let key = (wide ? 1 : 0) | (tall ? 2 : 0)
    let controller = controllers[key] ?? {
      guard let content = view as? OneNativeComposable else {
        preconditionFailure("native leaf must provide SwiftUI content")
      }
      let host = UIHostingController(rootView: AnyView(
        content.compositionContent().fixedSize(horizontal: wide, vertical: tall)))
      host.view.backgroundColor = .clear
      host.safeAreaRegions = []
      controllers[key] = host
      return host
    }()
    let size = controller.sizeThatFits(in: CGSize(width: width, height: height))
    // ios sizes a paste button only once it has been in a window, so a copy outside one stays empty.
    // the mounted content is at least as wide as it needs, and answers that when offered no width.
    guard size.height == 0, let mounted = view?.subviews.first else { return size }
    return mounted.sizeThatFits(CGSize(width: 0, height: height))
  }
}
