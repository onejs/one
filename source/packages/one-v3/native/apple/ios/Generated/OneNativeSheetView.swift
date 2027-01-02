import SwiftUI
import UIKit
#if arch(wasm32) || arch(wasm64)
@_spi(Peach) import UIKitCore
#endif

private struct OneSheetDetentEntry: Equatable {
  let key: String
  let type: String
  let value: Double

  var identifier: UISheetPresentationController.Detent.Identifier {
    switch type {
    case "medium": return .medium
    case "large": return .large
    case "fraction": return .init("one.fraction.\(value)")
    case "height": return .init("one.height.\(value)")
    default: return .large
    }
  }

  func makeDetent() -> UISheetPresentationController.Detent {
    switch type {
    case "medium":
      return .medium()
    case "large":
      return .large()
    case "fraction":
      let fraction = value
      return .custom(identifier: identifier) { context in
        min(context.maximumDetentValue, context.maximumDetentValue * fraction)
      }
    case "height":
      let height = value
      return .custom(identifier: identifier) { context in
        min(context.maximumDetentValue, height)
      }
    default:
      return .large()
    }
  }
}

// content a sheet presents. swiftui content in a sheet leaves its background to the
// sheet's own material, so the sheet tells its hosted content through the environment,
// before that content first builds.
private struct OneNativeSheetContentTrait: UITraitDefinition {
  static let defaultValue = false
}

private struct OneNativeSheetContentKey: EnvironmentKey, UITraitBridgedEnvironmentKey {
  static let defaultValue = false
  static func read(from traitCollection: UITraitCollection) -> Bool {
    traitCollection[OneNativeSheetContentTrait.self]
  }
  static func write(to mutableTraits: inout UIMutableTraits, value: Bool) {
    mutableTraits[OneNativeSheetContentTrait.self] = value
  }
}

extension EnvironmentValues {
  var oneNativeSheetContent: Bool {
    get { self[OneNativeSheetContentKey.self] }
    set { self[OneNativeSheetContentKey.self] = newValue }
  }
}

extension View {
  // the sheet's material shows through a stack in its content. a list is left alone: ios
  // clears it while the sheet rests partway and gives it back its ground at full height
  @ViewBuilder func oneNativeSheetContentBackground(_ sheet: Bool) -> some View {
    if sheet, #available(iOS 18.0, *) {
      containerBackground(.clear, for: .navigation)
    } else {
      self
    }
  }
}

private final class OneNativeSheetController: OneNativePresentationContentController {
  weak var contentView: UIView?
  var onLayout: ((CGRect) -> Void)?
  var fittedHeight: CGFloat = 0 {
    didSet {
      if fittedHeight != oldValue { applyFittedSize() }
    }
  }
  private var reportedSize: CGSize = .zero
  // the system's own card runs to the bottom of the screen, as on an open iPhone Duo.
  // uikit ignores a preferred height there, so the sheet fits its content by a detent
  private(set) var meetsBottomEdge = false
  var onMeetsBottomEdge: (() -> Void)?

  override func viewDidLoad() {
    super.viewDidLoad()
    edgesForExtendedLayout = .all
    extendedLayoutIncludesOpaqueBars = true
    attachContentIfNeeded()
  }

  private func applyFittedSize() {
    var width: CGFloat = 0
    // uikit needs both dimensions, and uses the actual screen once the container exists.
    if fittedHeight > 0, modalPresentationStyle == .formSheet,
      let sheet = sheetPresentationController, let container = sheet.containerView,
      container.traitCollection.horizontalSizeClass == .regular
    {
      let card = sheet.size(forChildContentContainer: self, withParentContainerSize: container.bounds.size)
      width = card.width
      // once a width is preferred, uikit answers with the preferred size instead of its own
      if preferredContentSize.width == 0 {
        meetsBottomEdge = card.height >= container.bounds.height - container.safeAreaInsets.bottom
      }
    }
    let size = CGSize(width: width, height: fittedHeight)
    if preferredContentSize != size { preferredContentSize = size }
    if meetsBottomEdge { onMeetsBottomEdge?() }
  }

  func setContent(_ next: UIView?, onLayout: ((CGRect) -> Void)?) {
    self.onLayout = onLayout
    if contentView !== next {
      if let previous = contentView, previous.superview === viewIfLoaded {
        previous.removeFromSuperview()
      }
      contentView = next
      reportedSize = .zero
    }
    if isViewLoaded {
      attachContentIfNeeded()
      view.setNeedsLayout()
    }
  }

  private func attachContentIfNeeded() {
    guard let content = contentView, let host = viewIfLoaded else { return }
    if content.superview !== host {
      content.oneNativeDetachMovedHosts(to: self)
      host.addSubview(content)
    }
    if host.bounds.width > 0 && host.bounds.height > 0 {
      content.frame = host.bounds
    }
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    if fittedHeight > 0 && preferredContentSize.width == 0 { applyFittedSize() }
    attachContentIfNeeded()
    if view.window != nil { reportContentSize() }
  }

  func reportContentSize() {
    let size = view.bounds.size
    guard size.width > 0, size.height > 0, reportedSize != size else { return }
    reportedSize = size
    onLayout?(CGRect(origin: .zero, size: size))
  }
}

@objcMembers public final class OneNativeSheetView: UIView, UISheetPresentationControllerDelegate {
  public var onChange: ((Bool, Int, Int) -> Void)?
  public var onDetentChange: ((String, Double, Int, Int) -> Void)?
  public var onDismiss: ((Int) -> Void)?

  private var controlled = OneNativeControlled(false)
  private var selectedDetent = OneNativeControlled("")
  private var controlsSelectedDetent = false
  private var detentEntries: [OneSheetDetentEntry] = []
  private var interactiveDismissDisabled = false
  private var presentationDragIndicator = "automatic"
  private var presentationBackground: UIColor?
  private var presentationCornerRadius: CGFloat?
  private var presentationBackgroundInteraction = "automatic"
  private var presentationBackgroundInteractionDetent = OneSheetDetentEntry(
    key: "large:0.0", type: "large", value: 0)
  private var presentationContentInteraction = "automatic"
  private var presentationSizing = "automatic"
  private var presentation = "sheet"
  private var appearance: UIUserInterfaceStyle = .unspecified
  private var measuredHeight: CGFloat = 0

  private weak var contentView: UIView?
  private var onLayout: ((CGRect) -> Void)?
  private var presentedController: OneNativeSheetController?
  private var presentedRevision: Int?
  private var appliedDetentSignature = ""
  private var isTransitioning = false
  private var awaitingPresenterTransition = false
  private var preparedController: OneNativeSheetController?
  private var preparing = false

  private static let fitDetentIdentifier = UISheetPresentationController.Detent.Identifier("one.fit")

  public override init(frame: CGRect) {
    super.init(frame: frame)
    registerForTraitChanges([UITraitUserInterfaceStyle.self]) { (view: OneNativeSheetView, _) in
      if let controller = view.presentedController ?? view.preparedController {
        oneNativeApplyPresentationAppearance(controller, style: view.appearance, anchor: view)
      }
    }
  }
  required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

  private func fitsByDetent(_ vc: OneNativeSheetController) -> Bool {
    presentationSizing == "fitToContents" || presentationSizing == "fitted" && vc.meetsBottomEdge
  }

  private var suppressesPresentationAnimation: Bool {
    guard interactiveDismissDisabled,
      presentationBackgroundInteraction == "enabled"
        || presentationBackgroundInteraction == "enabledUpThrough"
    else { return false }
    return true
  }

  private var reportLayout: (CGRect) -> Void {
    { [weak self] frame in
      guard let self, self.controlled.value else { return }
      self.onLayout?(frame)
    }
  }

  public func mountContent(_ view: UIView, onLayout: @escaping (CGRect) -> Void) {
    self.onLayout = onLayout
    self.contentView = view
    presentedController?.setContent(view, onLayout: reportLayout)
    if controlled.value && window != nil {
      syncPresentation()
    }
  }

  public func unmountContent(_ view: UIView) {
    onLayout = nil
    if contentView === view {
      contentView = nil
      presentedController?.setContent(nil, onLayout: nil)
      preparedController?.setContent(nil, onLayout: nil)
      preparedController = nil
    }
    view.removeFromSuperview()
  }

  public func setMeasuredHeight(_ height: CGFloat) {
    guard height.isFinite, height >= 0,
      (measuredHeight == 0) != (height == 0) || abs(measuredHeight - height) >= 0.5
    else { return }
    measuredHeight = height
    guard let vc = presentedController else { return }
    if presentationSizing == "fitted" { vc.fittedHeight = height }
    if fitsByDetent(vc) {
      if let sheet = vc.sheetPresentationController {
        if vc.presentingViewController != nil {
          sheet.animateChanges { sheet.invalidateDetents() }
        } else {
          sheet.invalidateDetents()
        }
      }
    }
  }

  public func setDetents(_ detents: [[String: Any]]) {
    let entries = detents.map { item -> OneSheetDetentEntry in
      let type = item["type"] as! String
      let value = item["value"] as! Double
      precondition(
        type == "medium" || type == "large" || type == "fraction" || type == "height",
        "invalid presentation detent")
      return OneSheetDetentEntry(key: "\(type):\(value)", type: type, value: value)
    }
    let changed = detentEntries != entries
    detentEntries = entries
    if changed {
      if !entries.contains(where: { $0.key == selectedDetent.value }), let first = entries.first {
        selectedDetent = OneNativeControlled(first.key)
      }
      if let vc = presentedController {
        applySheetConfiguration(to: vc, animated: vc.presentingViewController != nil)
      }
    }
  }

  public func configure(
    _ isPresented: Bool,
    acknowledgedEvent: Int,
    revision: Int,
    selectedDetentType: String,
    selectedDetentValue: Double,
    acknowledgedDetentEvent: Int,
    detentRevision: Int,
    interactiveDismissDisabled: Bool,
    presentationDragIndicator: String,
    presentationBackground: UIColor?,
    presentationCornerRadius: Double,
    presentationBackgroundInteraction: String,
    presentationBackgroundInteractionDetentType: String,
    presentationBackgroundInteractionDetentValue: Double,
    presentationContentInteraction: String,
    presentationSizing: String,
    presentation: String,
    colorScheme: String
  ) {
    if let next = controlled.applying(isPresented, acknowledged: acknowledgedEvent, revision: revision) {
      controlled = next
      if presentedRevision != nil { presentedRevision = controlled.revision }
    }
    let nextControlsDetent = !selectedDetentType.isEmpty
    if nextControlsDetent {
      let key = "\(selectedDetentType):\(selectedDetentValue)"
      if !controlsSelectedDetent {
        selectedDetent = OneNativeControlled(key)
      } else if let next = selectedDetent.applying(
        key, acknowledged: acknowledgedDetentEvent, revision: detentRevision)
      {
        selectedDetent = next
      }
    }
    controlsSelectedDetent = nextControlsDetent
    self.interactiveDismissDisabled = interactiveDismissDisabled
    self.presentationDragIndicator = presentationDragIndicator
    self.presentationBackground = presentationBackground
    self.presentationCornerRadius = presentationCornerRadius >= 0 ? CGFloat(presentationCornerRadius) : nil
    self.presentationBackgroundInteraction = presentationBackgroundInteraction
    self.presentationBackgroundInteractionDetent = OneSheetDetentEntry(
      key: "\(presentationBackgroundInteractionDetentType):\(presentationBackgroundInteractionDetentValue)",
      type: presentationBackgroundInteractionDetentType,
      value: presentationBackgroundInteractionDetentValue)
    self.presentationContentInteraction = presentationContentInteraction
    self.presentationSizing = presentationSizing
    self.presentation = presentation
    appearance = Self.userInterfaceStyle(colorScheme)

    if let vc = presentedController, controlled.value {
      applySheetConfiguration(to: vc, animated: vc.presentingViewController != nil)
    }
    syncPresentation()
  }

  public override func didMoveToWindow() {
    super.didMoveToWindow()
    if window != nil && controlled.value && presentedController == nil {
      syncPresentation()
    }
  }

  public override func layoutSubviews() {
    super.layoutSubviews()
    if window != nil && controlled.value && presentedController == nil {
      syncPresentation()
    }
  }

  private func syncPresentation() {
    guard !isTransitioning else { return }

    if controlled.value {
      guard presentedController == nil, window != nil, let content = contentView else { return }
      guard let presenter = Self.presentationTarget(for: self) else { return }
      if presenter.isBeingPresented || presenter.isBeingDismissed {
        waitForTransition(on: presenter)
        return
      }
      if let active = presenter.presentedViewController {
        if active.isBeingDismissed || active.isBeingPresented {
          waitForTransition(on: active)
          return
        }
        return
      }

      guard let vc = prepared(content) else { return }
      appliedDetentSignature = ""
      applyPresentationStyle(to: vc)
      applySheetConfiguration(to: vc, animated: false)
      vc.presentationController?.delegate = self

      presentedController = vc
      presentedRevision = controlled.revision
      let animated = !suppressesPresentationAnimation
      isTransitioning = true
      presenter.present(vc, animated: animated) { [weak self] in
        guard let self else { return }
        self.isTransitioning = false
        if self.presentedController === vc && vc.presentingViewController == nil {
          self.presentedController = nil
          self.presentedRevision = nil
        }
        self.syncPresentation()
      }
      if isTransitioning && vc.presentingViewController == nil && presenter.presentedViewController !== vc {
        isTransitioning = false
        presentedController = nil
        presentedRevision = nil
      }
    } else if let vc = presentedController {
      // a sheet already leaving has no claim on its presenter, which would dismiss itself
      if vc.isBeingDismissed {
        waitForTransition(on: vc)
        return
      }
      let revision = presentedRevision
      let animated = !suppressesPresentationAnimation
      // asked of the presenter, a dismissal also takes down whatever the sheet presents;
      // asked of the sheet, it would dismiss only that child and leave the sheet up
      if let presenter = vc.presentingViewController {
        isTransitioning = true
        presenter.dismiss(animated: animated) { [weak self] in
          guard let self else { return }
          self.isTransitioning = false
          if self.presentedController === vc {
            self.presentedController = nil
            vc.setContent(nil, onLayout: nil)
          }
          self.finishDismiss(revision: revision)
          self.syncPresentation()
        }
      } else {
        presentedController = nil
        vc.setContent(nil, onLayout: nil)
        finishDismiss(revision: revision)
      }
    }
  }

  // resolve the content placement after the originating mount so the subtree can be built
  // at the sheet size before UIKit attaches it in the presentation container.
  private func prepared(_ content: UIView) -> OneNativeSheetController? {
    if let vc = preparedController, vc.contentView === content { return vc }
    if preparing { return nil }
    preparing = true
    DispatchQueue.main.async { [weak self, weak content] in
      guard let self else { return }
      guard let content, content === self.contentView, let window = self.window, self.controlled.value,
        content.superview == nil else {
        self.preparing = false
        return
      }
      let vc = OneNativeSheetController()
      vc.onMeetsBottomEdge = { [weak self, weak vc] in
        guard let self, let vc else { return }
        self.applySheetConfiguration(to: vc, animated: false)
      }
      self.applyPresentationStyle(to: vc)
      self.appliedDetentSignature = ""
      self.applySheetConfiguration(to: vc, animated: false)
      #if arch(wasm32) || arch(wasm64)
      let initialSize = vc.sheetPresentationController?._peachPreparedContentSize(in: window) ?? window.bounds.size
      #else
      let initialSize = vc.sheetPresentationController?.size(
        forChildContentContainer: vc, withParentContainerSize: window.bounds.size) ?? window.bounds.size
      #endif
      vc.view.frame = CGRect(
        origin: .zero,
        size: initialSize.width > 0 && initialSize.height > 0 ? initialSize : window.bounds.size)
      vc.setContent(content, onLayout: self.reportLayout)
      vc.reportContentSize()
      self.preparedController = vc
      self.preparing = false
      self.syncPresentation()
    }
    return nil
  }

  private func waitForTransition(on controller: UIViewController) {
    guard !awaitingPresenterTransition else { return }
    awaitingPresenterTransition = true
    let resume: () -> Void = { [weak self] in
      DispatchQueue.main.async {
        guard let self else { return }
        self.awaitingPresenterTransition = false
        self.syncPresentation()
      }
    }
    if let coordinator = controller.transitionCoordinator,
      coordinator.animate(alongsideTransition: nil, completion: { _ in resume() })
    {
      return
    }
    resume()
  }

  private func finishDismiss(revision: Int?) {
    if !controlled.value { presentedRevision = nil }
    if !controlled.value, revision == controlled.revision {
      onDismiss?(controlled.revision)
    }
  }

  public func presentationControllerDidDismiss(_ presentationController: UIPresentationController) {
    // uikit delivers interactive dismissal here after the transition settles.
    guard let vc = presentedController, presentationController.presentedViewController === vc else { return }
    let revision = presentedRevision
    presentedController = nil
    vc.setContent(nil, onLayout: nil)
    if controlled.value {
      controlled.change(false)
      onChange?(false, controlled.eventCount, controlled.revision)
    }
    finishDismiss(revision: revision)
  }

  public func sheetPresentationControllerDidChangeSelectedDetentIdentifier(
    _ sheetPresentationController: UISheetPresentationController
  ) {
    guard let selectedId = sheetPresentationController.selectedDetentIdentifier,
      let next = detentEntries.first(where: { $0.identifier == selectedId })
    else { return }
    changeSelectedDetent(next)
  }

  private func changeSelectedDetent(_ next: OneSheetDetentEntry) {
    guard selectedDetent.value != next.key else { return }
    selectedDetent.change(next.key)
    if controlsSelectedDetent {
      onDetentChange?(next.type, next.value, selectedDetent.eventCount, selectedDetent.revision)
    }
  }

  private func applyPresentationStyle(to vc: OneNativeSheetController) {
    if presentation == "fullScreenCover" {
      vc.modalPresentationStyle = .fullScreen
    } else {
      switch presentationSizing {
      case "form", "fitted":
        vc.modalPresentationStyle = .formSheet
      default:
        vc.modalPresentationStyle = .pageSheet
      }
    }
  }

  private func applySheetConfiguration(to vc: OneNativeSheetController, animated: Bool) {
    if vc.isModalInPresentation != interactiveDismissDisabled {
      vc.isModalInPresentation = interactiveDismissDisabled
    }
    oneNativeApplyPresentationAppearance(vc, style: appearance, anchor: self)
    if #available(iOS 26.0, *) {
      let isSheetContent = presentation != "fullScreenCover"
      if !vc.traitOverrides.contains(OneNativeSheetContentTrait.self)
        || vc.traitOverrides[OneNativeSheetContentTrait.self] != isSheetContent
      {
        vc.traitOverrides[OneNativeSheetContentTrait.self] = isSheetContent
      }
    }
    let nextBackground: UIColor
    if let background = presentationBackground {
      nextBackground = background
    } else if presentation == "fullScreenCover" {
      nextBackground = .systemBackground
    } else if #available(iOS 26.0, *) {
      nextBackground = .clear
    } else {
      nextBackground = .systemBackground
    }
    if vc.view.backgroundColor != nextBackground {
      vc.view.backgroundColor = nextBackground
    }

    guard presentation != "fullScreenCover", let sheet = vc.sheetPresentationController else { return }
    sheet.delegate = self
    // fitting can turn the detents over to the content, so it comes before they are read
    vc.fittedHeight = presentationSizing == "fitted" ? measuredHeight : 0

    let fitsByDetent = self.fitsByDetent(vc)
    let nextDetentSignature = fitsByDetent
      ? "fit"
      : detentEntries.isEmpty
        ? "large"
        : detentEntries.map(\.key).joined(separator: ",")
    let detentsChanged = appliedDetentSignature != nextDetentSignature
    let targetSelectedId: UISheetPresentationController.Detent.Identifier? =
      fitsByDetent
      ? Self.fitDetentIdentifier
      : detentEntries.isEmpty
        ? .large
        : (detentEntries.first(where: { $0.key == selectedDetent.value }) ?? detentEntries.first)?.identifier
    let nextGrabber: Bool = {
      switch presentationDragIndicator {
      case "visible": return true
      case "hidden": return false
      default: return presentationSizing != "fitToContents" && detentEntries.count > 1
      }
    }()
    let nextUndimmed: UISheetPresentationController.Detent.Identifier? = {
      switch presentationBackgroundInteraction {
      case "enabled":
        return detentEntries.last?.identifier ?? .large
      case "enabledUpThrough":
        return presentationBackgroundInteractionDetent.identifier
      default:
        return nil
      }
    }()
    let nextExpands = presentationContentInteraction != "scrolls"
    let nextPageSizing = presentationSizing == "page"

    let needsSheetChange =
      detentsChanged
      || sheet.selectedDetentIdentifier != targetSelectedId
      || sheet.prefersGrabberVisible != nextGrabber
      || sheet.preferredCornerRadius != presentationCornerRadius
      || sheet.largestUndimmedDetentIdentifier != nextUndimmed
      || sheet.prefersScrollingExpandsWhenScrolledToEdge != nextExpands
      || (nextPageSizing && !sheet.prefersPageSizing)

    guard needsSheetChange else { return }

    let apply: () -> Void = { [weak self] in
      guard let self else { return }
      if detentsChanged {
        self.appliedDetentSignature = nextDetentSignature
        if fitsByDetent {
          let fit = UISheetPresentationController.Detent.custom(identifier: Self.fitDetentIdentifier) {
            [weak self] context in
            let h = self?.measuredHeight ?? 0
            return h > 0 ? min(context.maximumDetentValue, h) : context.maximumDetentValue * 0.5
          }
          sheet.detents = [fit]
        } else if self.detentEntries.isEmpty {
          sheet.detents = [.large()]
        } else {
          sheet.detents = self.detentEntries.map { $0.makeDetent() }
        }
      }
      if sheet.selectedDetentIdentifier != targetSelectedId {
        sheet.selectedDetentIdentifier = targetSelectedId
      }
      if sheet.prefersGrabberVisible != nextGrabber {
        sheet.prefersGrabberVisible = nextGrabber
      }
      if sheet.preferredCornerRadius != self.presentationCornerRadius {
        sheet.preferredCornerRadius = self.presentationCornerRadius
      }
      if sheet.largestUndimmedDetentIdentifier != nextUndimmed {
        sheet.largestUndimmedDetentIdentifier = nextUndimmed
      }
      if sheet.prefersScrollingExpandsWhenScrolledToEdge != nextExpands {
        sheet.prefersScrollingExpandsWhenScrolledToEdge = nextExpands
      }
      if nextPageSizing && !sheet.prefersPageSizing {
        sheet.prefersPageSizing = true
      }
    }

    if animated {
      sheet.animateChanges(apply)
    } else {
      apply()
    }
  }

  private static func userInterfaceStyle(_ scheme: String) -> UIUserInterfaceStyle {
    switch scheme {
    case "light": return .light
    case "dark": return .dark
    default: return .unspecified
    }
  }

  private static func presentationTarget(for host: UIView) -> UIViewController? {
    guard let nearest = host.oneNativeContainingController else { return nil }
    var root = nearest
    while let parent = root.parent { root = parent }
    var top = root
    while let presented = top.presentedViewController, !presented.isBeingDismissed {
      top = presented
    }
    // a sheet over the bare stack presents from its own screen so it leaves with that
    // screen on an interactive pop instead of staying over the screen beneath.
    guard top === root, !(nearest is UINavigationController), !(nearest is UITabBarController) else { return top }
    return nearest
  }

  public func reset() {
    onChange = nil
    onDetentChange = nil
    onDismiss = nil
    onLayout = nil
    awaitingPresenterTransition = false
    preparedController = nil
    if let vc = presentedController {
      presentedController = nil
      vc.setContent(nil, onLayout: nil)
      if !vc.isBeingDismissed { vc.presentingViewController?.dismiss(animated: false) }
    }
    isTransitioning = false
    presentedRevision = nil
    appliedDetentSignature = ""
    controlled = OneNativeControlled(false)
    selectedDetent = OneNativeControlled("")
    controlsSelectedDetent = false
    detentEntries = []
    interactiveDismissDisabled = false
    presentationDragIndicator = "automatic"
    presentationBackground = nil
    presentationCornerRadius = nil
    presentationBackgroundInteraction = "automatic"
    presentationBackgroundInteractionDetent = OneSheetDetentEntry(
      key: "large:0.0", type: "large", value: 0)
    presentationContentInteraction = "automatic"
    presentationSizing = "automatic"
    presentation = "sheet"
    appearance = .unspecified
    measuredHeight = 0
  }
}
