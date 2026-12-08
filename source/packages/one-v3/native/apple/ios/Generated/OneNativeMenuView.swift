import UIKit

@objcMembers
public final class OneNativeMenuView: UIView {
  public var onAction: ((String) -> Void)?
  public var onPrimaryAction: (() -> Void)?
  public var onValueChange: ((String, Bool, Int, Int, Int) -> Void)?
  public var onPickerChange: ((String, String, Int, Int) -> Void)?

  private var trigger: UIView?
  private var preview: UIView?
  private var button: UIButton?
  private var passiveTrigger: UIView?
  private var contextMenu: UIContextMenuInteraction?
  private var label = ""
  private var disabled = false
  private var hasPrimaryAction = false
  private var order: UIContextMenuConfiguration.ElementOrder = .automatic
  private var dismissBehavior = "automatic"
  private var presentsContextMenu = false
  private var items: [String: OneNativeMenuNode] = [:]
  private var children: [String: [OneNativeMenuNode]] = [:]
  private var propValues: [String: [Bool]] = [:]
  private var propPickerValues: [String: String] = [:]
  private var controlled = OneNativeControlled<[String: [Bool]]>([:])
  private var pickerControlled = OneNativeControlled<[String: String]>([:])
  private var itemsChanged = false
  private var generation = 0

  public override init(frame: CGRect) { super.init(frame: frame) }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  public func mountTrigger(_ view: UIView) {
    precondition(trigger == nil, "Swift.Menu expects one RN trigger container")
    trigger = view
    updateTrigger()
  }

  public func unmountTrigger(_ view: UIView) {
    guard trigger === view else { return }
    resetPresentation()
    trigger = nil
  }

  public func mountPreview(_ view: UIView) { preview = view }

  public func unmountPreview(_ view: UIView) {
    guard preview === view else { return }
    view.removeFromSuperview()
    preview = nil
  }

  public func configureItems(_ payload: [[String: Any]]) {
    let nodes = payload.map(OneNativeMenuNode.init)
    items = Dictionary(uniqueKeysWithValues: nodes.map { ($0.id, $0) })
    propValues = Dictionary(uniqueKeysWithValues: nodes.filter { $0.type == .toggle }.map { ($0.id, $0.values) })
    propPickerValues = Dictionary(uniqueKeysWithValues: nodes.filter { $0.type == .picker }.map { ($0.id, $0.selection) })
    children = Dictionary(grouping: nodes, by: \.parentId)
    itemsChanged = true
  }

  public func configure(
    _ triggerLabel: String,
    disabled: Bool,
    hasPrimaryAction: Bool,
    menuOrder: String,
    menuActionDismissBehavior: String,
    presentation: String,
    acknowledgedEvent: Int,
    pickerAcknowledgedEvent: Int,
    revision: Int
  ) {
    var menuChanged = itemsChanged || dismissBehavior != menuActionDismissBehavior
    itemsChanged = false
    if let next = controlled.applying(propValues, acknowledged: acknowledgedEvent, revision: revision) {
      menuChanged = menuChanged || next.value != controlled.value
      controlled = next
    }
    if let next = pickerControlled.applying(propPickerValues, acknowledged: pickerAcknowledgedEvent, revision: revision) {
      menuChanged = menuChanged || next.value != pickerControlled.value
      pickerControlled = next
    }
    let context = presentation == "contextMenu"
    let order = Self.menuOrder(menuOrder)
    let triggerChanged = label != triggerLabel || self.disabled != disabled ||
      self.hasPrimaryAction != hasPrimaryAction || self.order != order || presentsContextMenu != context
    if presentsContextMenu != context { resetPresentation() }
    label = triggerLabel
    self.disabled = disabled
    self.hasPrimaryAction = hasPrimaryAction
    self.order = order
    dismissBehavior = menuActionDismissBehavior
    presentsContextMenu = context
    if triggerChanged { updateTrigger() }
    if menuChanged { refreshVisibleMenu() }
  }

  private func updateTrigger() {
    guard let trigger else { return }
    if presentsContextMenu {
      if contextMenu == nil {
        let interaction = UIContextMenuInteraction(delegate: self)
        addInteraction(interaction)
        contextMenu = interaction
        addSubview(trigger)
      }
      if disabled { contextMenu?.dismissMenu() }
      isUserInteractionEnabled = !disabled
    } else {
      let button: UIButton
      if let existing = self.button {
        button = existing
      } else {
        button = UIButton(type: .custom)
        self.button = button
        let passive = UIView()
        passive.isUserInteractionEnabled = false
        passive.accessibilityElementsHidden = true
        passiveTrigger = passive
        button.addSubview(passive)
        passive.addSubview(trigger)
        button.addTarget(self, action: #selector(primaryAction), for: .primaryActionTriggered)
        let generation = self.generation
        button.menu = UIMenu(children: [UIDeferredMenuElement.uncached { [weak self] completion in
          guard let self, self.generation == generation else { completion([]); return }
          completion(self.menuElements("", dismiss: self.dismissBehavior, disabled: false))
        }])
        addSubview(button)
      }
      isUserInteractionEnabled = true
      if disabled { button.contextMenuInteraction?.dismissMenu() }
      button.isEnabled = !disabled
      button.showsMenuAsPrimaryAction = !hasPrimaryAction
      button.preferredMenuElementOrder = order
      button.accessibilityLabel = label
      button.isAccessibilityElement = true
    }
    setNeedsLayout()
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    if let button, let passiveTrigger {
      if button.frame != bounds { button.frame = bounds }
      if passiveTrigger.frame != button.bounds { passiveTrigger.frame = button.bounds }
      if let trigger, trigger.frame != passiveTrigger.bounds { trigger.frame = passiveTrigger.bounds }
    } else if let trigger, trigger.frame != bounds {
      trigger.frame = bounds
    }
  }

  public override func didMoveToWindow() {
    super.didMoveToWindow()
    if window == nil {
      contextMenu?.dismissMenu()
      button?.contextMenuInteraction?.dismissMenu()
    }
  }

  private func resetPresentation() {
    generation &+= 1
    if trigger?.superview === self || (passiveTrigger != nil && trigger?.superview === passiveTrigger) {
      trigger?.removeFromSuperview()
    }
    if let contextMenu {
      contextMenu.dismissMenu()
      removeInteraction(contextMenu)
    }
    button?.contextMenuInteraction?.dismissMenu()
    button?.removeFromSuperview()
    contextMenu = nil
    button = nil
    passiveTrigger = nil
  }

  public func reset() {
    resetPresentation()
    trigger = nil
    if let preview { unmountPreview(preview) }
    label = ""
    disabled = false
    hasPrimaryAction = false
    order = .automatic
    dismissBehavior = "automatic"
    presentsContextMenu = false
    isUserInteractionEnabled = true
    items = [:]
    children = [:]
    propValues = [:]
    propPickerValues = [:]
    controlled = OneNativeControlled([:])
    pickerControlled = OneNativeControlled([:])
    itemsChanged = false
  }

  private var active: Bool { window != nil && trigger != nil && !disabled }

  @objc private func primaryAction() {
    guard active, hasPrimaryAction else { return }
    onPrimaryAction?()
  }

  private func liveItem(_ id: String) -> OneNativeMenuNode? {
    guard active, let item = items[id], !item.disabled, !item.hidden else { return nil }
    var parentId = item.parentId
    while !parentId.isEmpty {
      guard let parent = items[parentId], !parent.disabled, !parent.hidden else { return nil }
      parentId = parent.parentId
    }
    return item
  }

  private func changeToggle(_ id: String) {
    guard let item = liveItem(id), item.type == .toggle,
          var values = controlled.value[id] else { return }
    let on = !values.isEmpty && values.prefix(item.values.count).allSatisfy { $0 }
    for index in values.indices.prefix(item.values.count) where values[index] == on {
      values[index] = !on
      var next = controlled.value
      next[id] = values
      controlled.change(next)
      onValueChange?(id, !on, index, controlled.eventCount, controlled.revision)
    }
    refreshVisibleMenu()
  }

  private func pick(_ id: String, value: String) {
    guard let item = liveItem(id), item.type == .picker,
          let option = liveItem(value), option.parentId == id, option.type == .action else { return }
    var next = pickerControlled.value
    next[id] = value
    guard pickerControlled.change(next) else { return }
    onPickerChange?(id, value, pickerControlled.eventCount, pickerControlled.revision)
    refreshVisibleMenu()
  }

  private static func menuOrder(_ value: String) -> UIContextMenuConfiguration.ElementOrder {
    switch value {
    case "priority": return .priority
    case "fixed": return .fixed
    default: return .automatic
    }
  }
}

extension OneNativeMenuView: UIContextMenuInteractionDelegate {
  public func contextMenuInteraction(
    _ interaction: UIContextMenuInteraction, configurationForMenuAtLocation location: CGPoint
  ) -> UIContextMenuConfiguration? {
    guard active else { return nil }
    let previewProvider: UIContextMenuContentPreviewProvider? = preview.map { preview in
      return { [weak preview] in
        guard let preview, !preview.bounds.isEmpty else { return nil }
        let controller = UIViewController()
        controller.preferredContentSize = preview.bounds.size
        preview.frame.origin = .zero
        controller.view.addSubview(preview)
        return controller
      }
    }
    let generation = self.generation
    let configuration = UIContextMenuConfiguration(identifier: nil, previewProvider: previewProvider) { [weak self] _ in
      guard let self, self.generation == generation else { return nil }
      return UIMenu(children: self.menuElements("", dismiss: self.dismissBehavior, disabled: false))
    }
    configuration.preferredMenuElementOrder = order
    return configuration
  }

  private func refreshVisibleMenu() {
    (contextMenu ?? button?.contextMenuInteraction)?.updateVisibleMenu { [self] menu in
      guard let item = items[menu.identifier.rawValue] else {
        return menu.replacingChildren(menuElements("", dismiss: dismissBehavior, disabled: false))
      }
      var dismiss = item.menuActionDismissBehavior
      var disabled = item.disabled
      var parentId = item.parentId
      while let parent = items[parentId] {
        if dismiss.isEmpty { dismiss = parent.menuActionDismissBehavior }
        disabled = disabled || parent.disabled
        parentId = parent.parentId
      }
      if dismiss.isEmpty { dismiss = dismissBehavior }
      let elements = item.type == .picker
        ? pickerOptions(item, dismiss: dismiss, disabled: disabled)
        : menuElements(item.id, dismiss: dismiss, disabled: disabled)
      return menu.replacingChildren(elements)
    }
  }

  private func action(
    _ item: OneNativeMenuNode, dismiss: String, disabled: Bool,
    state: UIMenuElement.State = .off, handler: @escaping (OneNativeMenuView) -> Void
  ) -> UIAction {
    var attributes: UIMenuElement.Attributes = []
    if disabled { attributes.insert(.disabled) }
    if item.role == "destructive" { attributes.insert(.destructive) }
    if item.menuActionDismissBehavior == "disabled" ||
      (item.menuActionDismissBehavior.isEmpty && dismiss == "disabled") {
      attributes.insert(.keepsMenuPresented)
    }
    let generation = self.generation
    return UIAction(title: item.title, image: item.image, identifier: UIAction.Identifier(item.id),
      discoverabilityTitle: item.help.isEmpty ? nil : item.help, attributes: attributes, state: state) { [weak self] _ in
      guard let self, self.generation == generation else { return }
      handler(self)
    }
  }

  private func pickerOptions(_ item: OneNativeMenuNode, dismiss: String, disabled: Bool) -> [UIMenuElement] {
    let selected = pickerControlled.value[item.id] ?? item.selection
    return (children[item.id] ?? []).filter { !$0.hidden }.map { option in
      action(option, dismiss: dismiss, disabled: disabled || option.disabled, state: option.id == selected ? .on : .off) {
        $0.pick(item.id, value: option.id)
      }
    }
  }

  private func menuElements(_ parentId: String, dismiss: String, disabled: Bool) -> [UIMenuElement] {
    var groups: [UIMenuElement] = []
    var run: [UIMenuElement] = []
    func closeRun() {
      guard !run.isEmpty else { return }
      groups.append(UIMenu(options: .displayInline, children: run))
      run = []
    }
    for item in children[parentId] ?? [] where !item.hidden {
      let itemDismiss = item.menuActionDismissBehavior.isEmpty ? dismiss : item.menuActionDismissBehavior
      let itemDisabled = disabled || item.disabled
      let identifier = UIMenu.Identifier(item.id)
      switch item.type {
      case .action:
        run.append(action(item, dismiss: dismiss, disabled: itemDisabled) { owner in
          guard owner.liveItem(item.id)?.type == .action else { return }
          owner.onAction?(item.id)
        })
      case .toggle:
        let values = (controlled.value[item.id] ?? []).prefix(item.values.count)
        let state: UIMenuElement.State =
          values.isEmpty ? .off : values.allSatisfy { $0 } ? .on : values.contains(true) ? .mixed : .off
        run.append(action(item, dismiss: dismiss, disabled: itemDisabled, state: state) { $0.changeToggle(item.id) })
      case .submenu:
        let generation = self.generation
        let deferred = UIDeferredMenuElement.uncached { [weak self] completion in
          guard let self, self.generation == generation else { completion([]); return }
          completion(self.menuElements(item.id, dismiss: itemDismiss, disabled: itemDisabled))
        }
        run.append(UIMenu(title: item.title, image: item.image, identifier: identifier, children: [deferred]))
      case .picker:
        run.append(UIMenu(title: item.title, image: item.image, identifier: identifier, options: .singleSelection,
          children: pickerOptions(item, dismiss: itemDismiss, disabled: itemDisabled)))
      case .section:
        closeRun()
        groups.append(UIMenu(title: item.title, options: .displayInline,
          children: menuElements(item.id, dismiss: itemDismiss, disabled: itemDisabled)))
      case .controlGroup:
        closeRun()
        groups.append(controlGroup(item, dismiss: itemDismiss, disabled: itemDisabled))
      case .divider:
        closeRun()
      }
    }
    if groups.isEmpty { return run }
    closeRun()
    return groups
  }

  private func controlGroup(_ item: OneNativeMenuNode, dismiss: String, disabled: Bool) -> UIMenuElement {
    let children = menuElements(item.id, dismiss: dismiss, disabled: disabled)
    switch item.controlGroupStyle {
    case "palette":
      return UIMenu(title: item.title, image: item.image, options: [.displayInline, .displayAsPalette], children: children)
    case "menu":
      return UIMenu(title: item.title, image: item.image, identifier: UIMenu.Identifier(item.id), children: children)
    case "compactMenu":
      let menu = UIMenu(title: item.title, image: item.image, options: .displayInline, children: children)
      menu.preferredElementSize = .small
      return menu
    default:
      let menu = UIMenu(title: item.title, image: item.image, options: .displayInline, children: children)
      menu.preferredElementSize = .medium
      return menu
    }
  }
}
private enum OneNativeMenuKind: String {
  case action
  case toggle
  case submenu
  case section
  case controlGroup
  case picker
  case divider
}
private struct OneNativeMenuNode {
  var image: UIImage? {
    systemImage.isEmpty ? nil : DirectSymbolStyle.cachedImage(
      named: systemImage,
      variableValue: nil,
      configuration: .unspecified,
      template: false
    )
  }
  let parentId: String
  let type: OneNativeMenuKind
  let id: String
  let title: String
  let systemImage: String
  let role: String
  let disabled: Bool
  let hidden: Bool
  let help: String
  let controlGroupStyle: String
  let values: [Bool]
  let selection: String
  let menuActionDismissBehavior: String
  init(_ item: [String: Any]) {
    parentId = item["parentId"] as! String
    type = OneNativeMenuKind(rawValue: item["type"] as! String)!
    id = item["id"] as! String
    title = item["title"] as! String
    systemImage = item["systemImage"] as! String
    role = item["role"] as! String
    disabled = item["disabled"] as! Bool
    hidden = item["hidden"] as! Bool
    help = item["help"] as! String
    controlGroupStyle = item["controlGroupStyle"] as! String
    values = item["values"] as! [Bool]
    selection = item["selection"] as! String
    menuActionDismissBehavior = item["menuActionDismissBehavior"] as! String
  }
}
