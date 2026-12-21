import UIKit

@MainActor
final class OneNativePresentation {
  private(set) var controller: UIViewController?
  private(set) var transitioning = false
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

  func present(
    from source: UIView, fromRoot: Bool = true, makeController: (UIViewController) -> UIViewController
  ) {
    guard controller == nil, !transitioning, let window = source.window,
      var presenter = source.oneNativeContainingController else { return }
    if fromRoot {
      while let parent = presenter.parent { presenter = parent }
    }
    while let next = presenter.presentedViewController {
      if next.isBeingDismissed { return waitForTransition(on: next) }
      presenter = next
    }
    if presenter.isBeingDismissed || presenter.isBeingPresented {
      return waitForTransition(on: presenter)
    }
    guard presenter.viewIfLoaded?.window === window else { return }

    let next = makeController(presenter)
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

  @discardableResult
  func dismiss(completion: (() -> Void)? = nil) -> Bool {
    guard !transitioning, let current = controller else { return false }
    if current.isBeingDismissed {
      waitForTransition(on: current)
      return false
    }
    guard let presenter = current.presentingViewController else {
      controller = nil
      completion?()
      return false
    }
    transitioning = true
    presenter.dismiss(animated: true) { [weak self] in
      guard let self, self.controller === current else { return }
      self.controller = nil
      self.transitioning = false
      completion?()
      self.onUpdate?()
    }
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
