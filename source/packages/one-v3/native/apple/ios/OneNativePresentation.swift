import UIKit

@MainActor
final class OneNativePresentation {
  private(set) var controller: UIViewController?
  private var transitioning = false
  private var scheduled = false
  private weak var awaitedTransition: UIViewController?
  var onUpdate: (() -> Void)?

  func scheduleUpdate() {
    guard !scheduled else { return }
    scheduled = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.scheduled = false
      self.onUpdate?()
    }
  }

  func present(from source: UIView, makeController: () -> UIViewController) {
    guard controller == nil, !transitioning, let window = source.window,
      var presenter = source.oneNativeContainingController else { return }
    while let parent = presenter.parent { presenter = parent }
    while let next = presenter.presentedViewController {
      if next.isBeingDismissed { return waitForTransition(on: next) }
      presenter = next
    }
    if presenter.isBeingDismissed || presenter.isBeingPresented {
      return waitForTransition(on: presenter)
    }
    guard presenter.viewIfLoaded?.window === window else { return }

    let next = makeController()
    controller = next
    transitioning = true
    presenter.present(next, animated: true) { [weak self] in
      guard let self, self.controller === next else {
        next.presentingViewController?.dismiss(animated: false)
        return
      }
      self.transitioning = false
      self.onUpdate?()
    }
  }

  func dismiss() {
    guard !transitioning, let current = controller else { return }
    if current.isBeingDismissed { return waitForTransition(on: current) }
    guard let presenter = current.presentingViewController else {
      controller = nil
      return
    }
    transitioning = true
    presenter.dismiss(animated: true) { [weak self] in
      guard let self, self.controller === current else { return }
      self.controller = nil
      self.transitioning = false
      self.onUpdate?()
    }
  }

  @discardableResult
  func didDismiss(_ dismissed: UIViewController) -> Bool {
    guard controller === dismissed, !transitioning else { return false }
    controller = nil
    return true
  }

  private func waitForTransition(on controller: UIViewController) {
    guard awaitedTransition !== controller else { return }
    awaitedTransition = controller
    if controller.transitionCoordinator?.animate(alongsideTransition: nil, completion: { [weak self, weak controller] _ in
      guard let self, self.awaitedTransition === controller else { return }
      self.awaitedTransition = nil
      self.scheduleUpdate()
    }) != true {
      awaitedTransition = nil
      scheduleUpdate()
    }
  }

  func reset() {
    let current = controller
    awaitedTransition = nil
    controller = nil
    transitioning = false
    if let current, !current.isBeingPresented, !current.isBeingDismissed {
      current.presentingViewController?.dismiss(animated: false)
    }
  }
}
