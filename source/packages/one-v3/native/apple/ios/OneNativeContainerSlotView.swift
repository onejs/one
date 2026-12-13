import SwiftUI
import UIKit

private final class SlotModel: ObservableObject {
  @Published var height: Double = 0
  // zero fills the width the container offers; a horizontal stack offers none, so a
  // slot in one takes an explicit width.
  @Published var width: Double = 0
  // the React Native subtree lives in the Fabric component view, which is the view
  // SwiftUI displays. the slot view itself is never shown.
  weak var content: UIView? {
    willSet {
      if content !== newValue { objectWillChange.send() }
    }
  }
  var onLayout: ((CGRect) -> Void)?
}

private struct SlotContent: View {
  @Environment(\.oneNativeSlotLayoutHost) private var layoutHost
  @Environment(\.oneNativeSlotScrollState) private var scrollState
  @ObservedObject var model: SlotModel
  @ObservedObject var style: OneNativeContainerStyle

  var body: some View {
    if let content = model.content {
      let slot = OneNativeSlot(
        content: content, mode: .fill, layoutHost: layoutHost?.view,
        onLayout: { frame in model.onLayout?(frame) }
      )
      Group {
        if model.width > 0 {
          slot.frame(width: model.width, height: model.height)
        } else {
          slot.frame(maxWidth: .infinity, minHeight: model.height, maxHeight: model.height)
        }
      }
      .oneNativeContainerStyle(style)
      .onGeometryChange(for: CGRect.self) { geometry in
        (scrollState?.isScrolling ?? false) ? .zero : geometry.frame(in: .global)
      } action: { _ in
        content.superview?.setNeedsLayout()
      }
    }
  }
}

@objcMembers
public final class OneNativeContainerSlotView: UIView, OneNativeComposable, OneNativeFocusedContent {
  private let model = SlotModel()
  @nonobjc private let style = OneNativeContainerStyle()
  private weak var compositionParent: OneNativeCompositionParent?

  @nonobjc var containsComposedFocus: Bool {
    guard let content = model.content, content.window != nil,
      let responder = oneNativeFirstResponderView()
    else { return false }
    return responder.isDescendant(of: content)
  }

  public var content: UIView? {
    get { model.content }
    set { model.content = newValue }
  }

  public var onLayout: ((CGRect) -> Void)? {
    get { model.onLayout }
    set { model.onLayout = newValue }
  }

  public var onSwiftStyleEvent: ((String, String) -> Void)? {
    get { style.onSDKEvent }
    set { style.onSDKEvent = newValue }
  }

  // list row modifiers are read when SwiftUI creates the row, so a change republishes it.
  public func configureSwiftStyle(_ dictionary: [String: Any]) {
    if style.update(dictionary, isRowModifier: OneNativeStyle.isListRowModifier) {
      compositionParent?.refreshRow(for: self)
    }
  }

  public func configure(height: Double, width: Double) {
    if model.height != height { model.height = height }
    if model.width != width { model.width = width }
  }

  public func compositionContent() -> AnyView { AnyView(SlotContent(model: model, style: style)) }

  public var rowID: String? { style.rowID }

  // SwiftUI proposes the box, so publication tells the slot nothing it needs beyond
  // whether swiftStyle events may fire.
  public func composeInto(_ parent: OneNativeCompositionParent) {
    compositionParent = parent
    style.active = parent.compositionActive
  }

  public func propagateActive(_ active: Bool) { style.active = active }

  // React Native recycles the slot's view in the same transaction that unmounts it, and
  // asserts it has no superview. SwiftUI dismantles the representable later, so the view
  // has to leave the SwiftUI tree here.
  public func decompose() {
    compositionParent = nil
    style.active = false
    model.content?.removeFromSuperview()
  }

  public func reset() {
    compositionParent = nil
    style.active = false
    style.reset()
    model.content?.removeFromSuperview()
    model.height = 0
    model.width = 0
  }
}
