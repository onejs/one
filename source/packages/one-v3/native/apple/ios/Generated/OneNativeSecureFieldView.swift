import SwiftUI
import UIKit

@objcMembers public final class OneNativeSecureFieldView: UIView, OneNativeComposable, OneNativeFocusedContent, OneNativeDirectMeasure, OneNativeTextInputOwner {
  public var onSDKEvent: ((String, String) -> Void)?
  public var onChange: ((String, Int, Int) -> Void)?
  public var onFocusChange: ((Bool, Int, Int) -> Void)?
  public var onSubmit: ((Int) -> Void)?
  public var onHeight: ((CGFloat) -> Void)?

  private let input = OneNativeTextInputHost(secure: true)
  @nonobjc var containsComposedFocus: Bool { input.containsFocus }

  public override init(frame: CGRect) {
    super.init(frame: frame)
    input.attach(to: self)
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func configureAccessibility(_ label: String, hint: String, value: String, identifier: String) {
    input.configureAccessibility(OneNativeAccessibility(label: label, hint: hint, value: value, identifier: identifier))
  }

  public func configureStyle(_ style: [String: Any]) {
    input.configureStyle(OneNativeStyle(dictionary: style))
  }

  public func configure(_ value: String, acknowledgedEvent: Int, revision: Int, syncStateId: Int, focused: Bool, acknowledgedFocusEvent: Int, focusRevision: Int, label: String, prompt: String) {
    input.configure(value, acknowledgedEvent: acknowledgedEvent, revision: revision, syncStateId: syncStateId,
                    focused: focused, acknowledgedFocusEvent: acknowledgedFocusEvent, focusRevision: focusRevision,
                    label: label, prompt: prompt)
  }

  public func compositionContent() -> AnyView { input.compositionContent() }
  public func composeInto(_ parent: OneNativeCompositionParent) { input.composeInto(parent) }
  public func decompose() { input.decompose() }
  public func propagateActive(_ active: Bool) { input.propagateActive(active) }
  public override func didMoveToWindow() { super.didMoveToWindow(); input.update() }
  public override func layoutSubviews() { super.layoutSubviews(); input.update() }
  public func directSizeThatFits(_ size: CGSize) -> CGSize? { input.directSizeThatFits(size) }
  public func reset() { input.reset() }
}
