import UIKit

@MainActor
@objcMembers public final class PeachAlertController: UIAlertController {
  private var alertWindow: UIWindow?
  public var deliver: (() -> Void)?

  @objc(makeWithTitle:message:style:anchor:)
  public static func make(
    title: String?, message: String?, style: UIAlertController.Style, anchor: UIView?
  ) -> PeachAlertController {
    let alert = PeachAlertController(title: title, message: message, preferredStyle: style)
    if let anchor, let popover = alert.popoverPresentationController {
      popover.sourceView = anchor
      let bounds = anchor.bounds
      popover.sourceRect = bounds.isEmpty ? CGRect(x: bounds.midX, y: bounds.midY, width: 1, height: 1) : bounds
    }
    return alert
  }

  @objc(showInWindow:)
  public func show(in window: UIWindow) {
    guard let scene = window.windowScene else { return }
    if overrideUserInterfaceStyle == .unspecified {
      overrideUserInterfaceStyle = window.overrideUserInterfaceStyle
    }
    let overlay = UIWindow(windowScene: scene)
    overlay.frame = scene.coordinateSpace.bounds
    let presenter = UIViewController()
    overlay.rootViewController = presenter
    overlay.windowLevel = UIWindow.Level(rawValue: UIWindow.Level.alert.rawValue + 1)
    alertWindow = overlay
    overlay.makeKeyAndVisible()
    presenter.present(self, animated: true)
  }

  public func hide() {
    alertWindow?.isHidden = true
    alertWindow?.windowScene = nil
    alertWindow = nil
  }

  public override func viewDidDisappear(_ animated: Bool) {
    super.viewDidDisappear(animated)
    let callback = deliver
    deliver = nil
    hide()
    callback?()
  }
}

@MainActor
@objcMembers public final class PeachSystemDialogView: UIView {
  private let presentation = OneNativePresentation()
  private weak var selectedController: UIAlertController?
  private var controlled = OneNativeControlled(false)
  private var actions: [OneNativeDialogAction] = []
  private var kind: UIAlertController.Style = .alert
  private var title = ""
  private var message = ""

  public var onChange: ((Bool, Int, Int) -> Void)?
  public var onAction: ((String) -> Void)?

  public override init(frame: CGRect) {
    super.init(frame: frame)
    presentation.onUpdate = { [weak self] in self?.syncPresentation() }
  }

  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public override func didMoveToWindow() {
    super.didMoveToWindow()
    presentation.scheduleUpdate()
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    presentation.scheduleUpdate()
  }

  public func configure(
    _ value: Bool, acknowledgedEvent: Int, revision: Int, title: String, message: String,
    asSheet: Bool
  ) {
    let nextKind: UIAlertController.Style = asSheet ? .actionSheet : .alert
    if kind != nextKind {
      presentation.reset()
      selectedController = nil
      kind = nextKind
    }
    if let next = controlled.applying(value, acknowledged: acknowledgedEvent, revision: revision) {
      controlled = next
    }
    self.title = title
    self.message = message
    presentation.scheduleUpdate()
  }

  public func setActions(_ items: [[String: Any]]) {
    actions = items.map { item in
      OneNativeDialogAction(id: item["id"] as! String, label: item["label"] as! String, role: item["role"] as? String ?? "")
    }
    presentation.scheduleUpdate()
  }

  private func syncPresentation() {
    if let selectedController, presentation.controller === selectedController {
      presentation.dismiss()
      if presentation.controller === selectedController { return }
    }
    selectedController = nil
    guard controlled.value else {
      presentation.dismiss()
      return
    }
    if let current = presentation.controller as? UIAlertController {
      applyAppearance(to: current)
      return
    }
    guard window != nil, !actions.isEmpty else { return }
    presentation.present(from: self) { _ in makeController() }
  }

  private func makeController() -> UIAlertController {
    let localizedTitle = title.isEmpty ? nil : Bundle.main.localizedString(forKey: title, value: nil, table: nil)
    let alert = PeachAlertController.make(
      title: localizedTitle, message: message.isEmpty ? nil : message, style: kind, anchor: self
    )
    var hasCancel = false
    for item in actions {
      let actionStyle: UIAlertAction.Style
      switch item.role {
      case "destructive": actionStyle = .destructive
      case "cancel" where !hasCancel:
        actionStyle = .cancel
        hasCancel = true
      default: actionStyle = .default
      }
      alert.addAction(UIAlertAction(title: item.label, style: actionStyle) { [weak self, weak alert] _ in
        guard let alert else { return }
        self?.select(item.id, in: alert)
      })
    }
    if kind == .actionSheet, !hasCancel {
      alert.addAction(UIAlertAction(title: NSLocalizedString("Cancel", comment: ""), style: .cancel) {
        [weak self, weak alert] _ in
        guard let alert else { return }
        self?.select(nil, in: alert)
      })
    }
    applyAppearance(to: alert)
    return alert
  }

  private func applyAppearance(to alert: UIAlertController) {
    let appearance = traitCollection.userInterfaceStyle
    if alert.overrideUserInterfaceStyle != appearance { alert.overrideUserInterfaceStyle = appearance }
    alert.view.tintColor = tintColor
  }

  private func select(_ id: String?, in alert: UIAlertController) {
    guard presentation.controller === alert, selectedController == nil else { return }
    selectedController = alert
    let revision = controlled.revision
    if window != nil, let id { onAction?(id) }
    if presentation.controller === alert, controlled.revision == revision, window != nil, controlled.change(false) {
      onChange?(false, controlled.eventCount, controlled.revision)
    }
    presentation.scheduleUpdate()
  }

  public func reset() {
    presentation.reset()
    selectedController = nil
    controlled = OneNativeControlled(false)
    actions = []
    kind = .alert
    title = ""
    message = ""
    onChange = nil
    onAction = nil
  }
}
