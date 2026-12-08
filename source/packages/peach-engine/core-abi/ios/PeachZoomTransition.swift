import UIKit

@objcMembers public final class PeachZoomMarker: NSObject {
  @objc(sourceViewForIdentifier:)
  public static func sourceView(forIdentifier identifier: String) -> UIView? {
    OneZoomManager.shared.sourceRepository.getSource(identifier: identifier)?.view
  }


  private let detectsAlignment: Bool
  private weak var view: UIView?
  private var identifier = ""
  private var alignment: CGRect?
  private var animateAspectRatioChange = false

  public init(detectsAlignment: Bool) {
    self.detectsAlignment = detectsAlignment
  }

  @objc(configureWithIdentifier:alignment:animateAspectRatioChange:)
  public func configure(identifier nextIdentifier: String, alignment: NSValue?, animateAspectRatioChange: Bool) {
    if detectsAlignment && !identifier.isEmpty && identifier != nextIdentifier { return }
    if identifier != nextIdentifier { unregister() }
    identifier = nextIdentifier
    self.alignment = alignment?.cgRectValue
    self.animateAspectRatioChange = animateAspectRatioChange
    register()
  }

  public func setContent(_ child: UIView?) {
    guard child !== view else { return }
    unregister()
    view = child
    register()
  }

  private func register() {
    guard let view, !identifier.isEmpty else { return }
    let manager = OneZoomManager.shared
    if detectsAlignment {
      manager.alignmentViewRepository.addIfNotExists(identifier: identifier, alignmentView: view)
    } else {
      let repository = manager.sourceRepository
      if let current = repository.getSource(identifier: identifier), current.view === view {
        current.alignment = alignment
        current.animateAspectRatioChange = animateAspectRatioChange
      } else {
        repository.registerSource(identifier: identifier, source: SourceInfo(
          view: view, alignment: alignment, animateAspectRatioChange: animateAspectRatioChange))
      }
    }
  }

  private func unregister() {
    guard let view, !identifier.isEmpty else { return }
    let manager = OneZoomManager.shared
    if detectsAlignment {
      manager.alignmentViewRepository.removeIfSame(identifier: identifier, alignmentView: view)
    } else {
      manager.sourceRepository.unregisterSource(identifier: identifier, view: view)
    }
  }
}

@objcMembers public final class PeachZoomTransition: NSObject {
  private weak var controller: UIViewController?
  public let identifier: String
  public let usesBarButtonItem: Bool
  private var transition: UIViewController.Transition?
  private var destinationAlignment: CGRect?
  private var hiddenSource: String?
  // minX, maxX, minY, maxY; a nil edge does not limit the dismissal
  private var dismissalBounds: [NSNumber?] = []
  private var gestureEnabled = true
  private var alignmentYOffset: (() -> CGFloat)?

  public init(
    controller: UIViewController,
    identifier: String,
    barButtonItem: ((UIViewController) -> UIBarButtonItem?)?
  ) {
    self.controller = controller
    self.identifier = identifier
    usesBarButtonItem = barButtonItem != nil
    super.init()
    let options = UIViewController.Transition.ZoomOptions()
    options.interactiveDismissShouldBegin = { [weak self] context in
      guard let self, gestureEnabled else { return false }
      let point = context.location
      if dismissalBounds.count == 4 {
        if let min = dismissalBounds[0], point.x < min.doubleValue { return false }
        if let max = dismissalBounds[1], point.x > max.doubleValue { return false }
        if let min = dismissalBounds[2], point.y < min.doubleValue { return false }
        if let max = dismissalBounds[3], point.y > max.doubleValue { return false }
      }
      return true
    }
    if let barButtonItem {
      guard #available(iOS 26.0, *) else { return }
      let transition = UIViewController.Transition.zoom(options: options, sourceBarButtonItemProvider: { context in
        barButtonItem(context.sourceViewController)
      })
      self.transition = transition
      controller.preferredTransition = transition
      return
    }
    options.alignmentRectProvider = { [weak self] context in
      guard let self,
        let source = OneZoomManager.shared.sourceRepository.getSource(identifier: identifier)
      else { return nil }
      guard let alignment = OneZoomManager.shared.alignmentViewRepository.get(identifier: identifier)
      else { return destinationAlignment ?? source.alignment }
      // uikit can ask before the destination's native inset reaches its route content.
      let rect = alignment.convert(alignment.bounds, to: context.zoomedViewController.view)
        .offsetBy(dx: 0, dy: alignmentYOffset?() ?? 0)
      destinationAlignment = source.animateAspectRatioChange
        ? rect.oneZoomCropped(toAspectOf: source.view?.bounds.size ?? .zero) : rect
      return destinationAlignment
    }
    let transition = UIViewController.Transition.zoom(options: options) { [weak self] context in
      guard let self,
        let view = PeachZoomMarker.sourceView(forIdentifier: identifier)
      else { return nil }
      if hiddenSource == nil {
        hiddenSource = identifier
        OneZoomHiddenSources.shared.hide(identifier)
      }
      context.zoomedViewController.transitionCoordinator?.animate(alongsideTransition: nil) {
        [weak self, weak zoomed = context.zoomedViewController] result in
        if !result.isCancelled && zoomed?.parent == nil { self?.showSource() }
      }
      return view
    }
    self.transition = transition
    controller.preferredTransition = transition
  }

  @objc(configureWithMinX:maxX:minY:maxY:gestureEnabled:alignmentYOffset:)
  public func configure(
    minX: NSNumber?, maxX: NSNumber?, minY: NSNumber?, maxY: NSNumber?, gestureEnabled: Bool,
    alignmentYOffset: (() -> CGFloat)?
  ) {
    dismissalBounds = [minX, maxX, minY, maxY]
    self.gestureEnabled = gestureEnabled
    self.alignmentYOffset = alignmentYOffset
  }

  public func detach() {
    if controller?.preferredTransition === transition { controller?.preferredTransition = nil }
    showSource()
  }

  private func showSource() {
    guard let hiddenSource else { return }
    self.hiddenSource = nil
    OneZoomHiddenSources.shared.show(hiddenSource)
  }

  deinit {
    guard let hiddenSource else { return }
    DispatchQueue.main.async { OneZoomHiddenSources.shared.show(hiddenSource) }
  }
}
