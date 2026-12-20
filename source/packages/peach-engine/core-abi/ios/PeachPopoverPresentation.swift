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

@MainActor
@objcMembers public final class PeachPopoverPresentation: NSObject {
  private let presentation = OneNativePresentation()
  private weak var source: UIView?
  private weak var content: UIView?
  private var controlled = OneNativeControlled(false)
  private var size = CGSize.zero
  private var outsideView: UIView? {
    didSet { oldValue?.removeFromSuperview() }
  }

  public var onDismissRequest: ((Int) -> Bool)?
  public var onDismiss: ((Int, Int) -> Void)?

  public override init() {
    super.init()
    presentation.onUpdate = { [weak self] in self?.syncPresentation() }
  }

  public func configure(_ open: Bool, acknowledgedEvent: Int, revision: Int, size: CGSize) {
    if let next = controlled.applying(open, acknowledged: acknowledgedEvent, revision: revision) {
      controlled = next
    }
    self.size = size
  }

  public func mount(from source: UIView, content: UIView) {
    self.source = source
    self.content = content
    syncPresentation()
  }

  private func syncPresentation() {
    guard !presentation.transitioning else { return }
    guard controlled.value else {
      dismiss()
      return
    }
    guard let source, !source.bounds.isEmpty, size.width > 0, size.height > 0, let content else { return }
    if let current = presentation.controller {
      if source.window != nil, current.preferredContentSize != size { current.preferredContentSize = size }
      return
    }

    presentation.present(from: source, fromRoot: false) { presenter in
      let controller = PeachPopoverController()
      controller.outsidePress = { [weak self] in self?.requestDismissal() ?? false }
      controller.modalPresentationStyle = .popover
      controller.preferredContentSize = size
      controller.view.bounds = CGRect(origin: .zero, size: size)
      controller.content = content
      content.frame = controller.view.bounds
      content.autoresizingMask = [.flexibleWidth, .flexibleHeight]

      // passthrough delivers outside presses independently of adaptive dismissal.
      let outside = UIView(frame: presenter.view.bounds)
      outside.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      outside.addGestureRecognizer(UITapGestureRecognizer(target: self, action: #selector(outsideTap)))
      presenter.view.addSubview(outside)
      outsideView = outside
      let popover = controller.popoverPresentationController!
      popover.delegate = controller
      PeachPopoverController.configure(
        popover, sourceView: source, sourceItem: nil, sourceRect: popover.sourceRect,
        arrows: popover.permittedArrowDirections, passthroughViews: [outside]
      )
      return controller
    }
  }

  @objc private func outsideTap() { _ = requestDismissal() }

  private func requestDismissal() -> Bool {
    guard controlled.value, !presentation.transitioning, let current = presentation.controller,
      current.presentingViewController != nil, !current.isBeingDismissed else { return false }
    let revision = controlled.revision
    guard onDismissRequest?(revision) == true, controlled.value, controlled.revision == revision,
      presentation.controller === current else { return false }
    return dismiss(revision: revision)
  }

  @discardableResult
  private func dismiss(revision: Int? = nil) -> Bool {
    presentation.dismiss { [weak self] in
      guard let self else { return }
      self.outsideView = nil
      if let revision, self.controlled.revision == revision, self.controlled.change(false) {
        self.onDismiss?(self.controlled.eventCount, revision)
      }
    }
  }

  public func reset() {
    controlled.adopt(false)
    source = nil
    content = nil
    presentation.controller?.popoverPresentationController?.delegate = nil
    outsideView = nil
    presentation.reset()
  }
}
