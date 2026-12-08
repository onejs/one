import UIKit

@MainActor
@objcMembers public final class PeachPopoverController: OneNativePresentationContentController, UIPopoverPresentationControllerDelegate {
  public weak var content: UIView? {
    didSet {
      guard oldValue !== content else { return }
      if let oldValue, oldValue.superview === viewIfLoaded { oldValue.removeFromSuperview() }
      if isViewLoaded { attachContent() }
    }
  }

  public var outsidePress: (() -> Bool)?

  public override func viewDidLoad() {
    super.viewDidLoad()
    view.backgroundColor = .clear
    attachContent()
  }

  private func attachContent() {
    guard let content else { return }
    if content.superview !== view {
      content.oneNativeDetachMovedHosts(to: self)
      view.addSubview(content)
    }
    view.setNeedsLayout()
  }

  public override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    let size = view.bounds.size
    guard view.window != nil, size.width > 0, size.height > 0 else { return }
    content?.frame = view.bounds
  }

  public override func accessibilityPerformEscape() -> Bool {
    outsidePress?() ?? super.accessibilityPerformEscape()
  }

  public func adaptivePresentationStyle(
    for controller: UIPresentationController, traitCollection: UITraitCollection
  ) -> UIModalPresentationStyle {
    .none
  }

  public func presentationControllerShouldDismiss(_ presentationController: UIPresentationController) -> Bool {
    outsidePress == nil
  }

  @objc(configurePopover:sourceView:sourceItem:sourceRect:arrows:passthroughViews:)
  public static func configure(
    _ popover: UIPopoverPresentationController,
    sourceView: UIView?, sourceItem: (any UIPopoverPresentationControllerSourceItem)?,
    sourceRect: CGRect, arrows: UIPopoverArrowDirection, passthroughViews: [UIView]?
  ) {
    if popover.sourceView !== sourceView { popover.sourceView = sourceView }
    if popover.sourceItem !== sourceItem { popover.sourceItem = sourceItem }
    if popover.sourceRect != sourceRect { popover.sourceRect = sourceRect }
    if popover.permittedArrowDirections != arrows { popover.permittedArrowDirections = arrows }
    if popover.passthroughViews != passthroughViews { popover.passthroughViews = passthroughViews }
  }
}
