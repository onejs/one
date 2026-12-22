import type { QLPreviewController } from "../../../native/apple/sdk/ios-types/QuickLook.js";
import type { UIViewController } from "../../../native/apple/sdk/ios-types/UIKit.js";
import type { ColorValue, ViewProps } from "../../style/nativeStyleTypes.js";
import type { AreaChartStyle, BarChartStyle, ChartDataPoint, ChartType, LineChartStyle, PieChartStyle, PointChartStyle, RectangleChartStyle, RuleChartStyle } from "../chartTypes.js";
import type { NativeHandleCallback } from "../nativeHandle.ios.js";
import type { NativeState } from "../syncNativeState.js";
import type { SFSymbolName } from "./sfSymbolNames.js";
import type * as Styles from "./swiftui.js";
export declare const glassEffects: readonly ['regular', 'clear', 'identity'];
export type GlassEffect = (typeof glassEffects)[number];
export declare const glassEffectShapes: readonly ['capsule', 'circle', 'containerRelativeShape', 'ellipse', 'rectangle', 'roundedRectangle'];
export type GlassEffectShape = (typeof glassEffectShapes)[number];
export declare const materials: readonly ['ultraThin', 'thin', 'regular', 'thick', 'ultraThick'];
export type Material = (typeof materials)[number];
export type SDKAccentColor = 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary';
export type SDKAccessibilityActivationPointWithUnitPoint = 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
export type SDKAccessibilityAddTraits = 'isButton' | 'isHeader' | 'isSelected' | 'isLink' | 'isSearchField' | 'isImage' | 'playsSound' | 'isKeyboardKey' | 'isStaticText' | 'isSummaryElement' | 'updatesFrequently' | 'startsMediaSession' | 'allowsDirectInteraction' | 'causesPageTurn' | 'isModal' | 'isToggle' | 'isTabBar';
export type SDKAccessibilityAdjustableAction = 'increment' | 'decrement';
export type SDKAccessibilityElement = 'ignore' | 'contain' | 'combine';
export type SDKAccessibilityHeading = 'unspecified' | 'h1' | 'h2' | 'h3' | 'h4' | 'h5' | 'h6';
export type SDKAccessibilityRemoveTraits = 'isButton' | 'isHeader' | 'isSelected' | 'isLink' | 'isSearchField' | 'isImage' | 'playsSound' | 'isKeyboardKey' | 'isStaticText' | 'isSummaryElement' | 'updatesFrequently' | 'startsMediaSession' | 'allowsDirectInteraction' | 'causesPageTurn' | 'isModal' | 'isToggle' | 'isTabBar';
export type SDKAccessibilityScrollAction = 'top' | 'leading' | 'bottom' | 'trailing';
export type SDKAccessibilityTextContentType = 'plain' | 'console' | 'fileSystem' | 'messaging' | 'narrative' | 'sourceCode' | 'spreadsheet' | 'wordProcessing';
export type SDKAccessibilityWithActivationPoint = 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
export type SDKAccessibilityWithAddTraits = 'isButton' | 'isHeader' | 'isSelected' | 'isLink' | 'isSearchField' | 'isImage' | 'playsSound' | 'isKeyboardKey' | 'isStaticText' | 'isSummaryElement' | 'updatesFrequently' | 'startsMediaSession' | 'allowsDirectInteraction' | 'causesPageTurn' | 'isModal' | 'isToggle' | 'isTabBar';
export type SDKAccessibilityWithRemoveTraits = 'isButton' | 'isHeader' | 'isSelected' | 'isLink' | 'isSearchField' | 'isImage' | 'playsSound' | 'isKeyboardKey' | 'isStaticText' | 'isSummaryElement' | 'updatesFrequently' | 'startsMediaSession' | 'allowsDirectInteraction' | 'causesPageTurn' | 'isModal' | 'isToggle' | 'isTabBar';
export type SDKAddPassToWalletButtonStyle = 'black' | 'blackOutline';
export type SDKAllowedDynamicRange = 'standard' | 'constrainedHigh' | 'high';
export declare const sdkAnimationValues: readonly ['default', 'interpolatingSpring', 'spring', 'interactiveSpring', 'smooth', 'snappy', 'bouncy', 'easeInOut', 'easeIn', 'easeOut', 'linear'];
export type SDKAnimation = (typeof sdkAnimationValues)[number];
export type SDKAsyncImageURLSession = 'shared';
export type SDKAutocapitalization = 'allCharacters' | 'none' | 'sentences' | 'words';
export type SDKBackgroundStyle = 'placeholder' | 'link' | 'selection' | 'windowBackground' | 'fill' | 'regularMaterial' | 'thickMaterial' | 'thinMaterial' | 'ultraThinMaterial' | 'ultraThickMaterial' | 'bar' | 'primary' | 'secondary' | 'tertiary' | 'quaternary' | 'quinary' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'separator' | 'background' | 'foreground' | 'tint';
export type SDKBadgeProminence = 'decreased' | 'standard' | 'increased';
export type SDKBlendMode = 'normal' | 'multiply' | 'screen' | 'overlay' | 'darken' | 'lighten' | 'colorDodge' | 'colorBurn' | 'softLight' | 'hardLight' | 'difference' | 'exclusion' | 'hue' | 'saturation' | 'color' | 'luminosity' | 'sourceAtop' | 'destinationOver' | 'destinationOut' | 'plusDarker' | 'plusLighter';
export type SDKButtonBorderShape = 'automatic' | 'capsule' | 'roundedRectangle' | 'circle';
export type SDKButtonRepeatBehavior = 'automatic' | 'enabled' | 'disabled';
export type SDKButtonSizing = 'automatic' | 'flexible' | 'fitted';
export type SDKButtonStyle = 'automatic' | 'glass' | 'borderless' | 'glassProminent' | 'plain' | 'bordered' | 'borderedProminent';
export type SDKClipShape = 'buttonBorder' | 'rect' | 'capsule' | 'ellipse' | 'circle' | 'containerRelative' | 'textInputBorder';
export type SDKColorMultiply = 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary';
export type SDKColorScheme = 'light' | 'dark';
export type SDKContainerShape = 'buttonBorder' | 'rect' | 'capsule' | 'ellipse' | 'circle' | 'containerRelative' | 'textInputBorder';
export type SDKContentShape = 'buttonBorder' | 'rect' | 'capsule' | 'ellipse' | 'circle' | 'containerRelative' | 'textInputBorder';
export type SDKContentTransition = 'symbolEffect' | 'identity' | 'opacity' | 'interpolate';
export type SDKControlGroupStyle = 'palette' | 'automatic' | 'navigation' | 'menu' | 'compactMenu';
export type SDKControlSize = 'mini' | 'small' | 'regular' | 'large' | 'extraLarge';
export type SDKDatePickerStyle = 'wheel' | 'automatic' | 'graphical' | 'compact';
export type SDKDefaultAdaptableTabBarPlacement = 'automatic' | 'tabBar' | 'sidebar';
export type SDKDefaultAppStorage = 'standard';
export type SDKDefaultHoverEffect = 'automatic' | 'highlight' | 'lift';
export type SDKDefaultScrollAnchorWithOptionalUnitPoint = 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
export type SDKDefaultTabBarPlacement = 'automatic' | 'tabBar' | 'sidebar';
export type SDKDefersSystemGestures = 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
export type SDKDisclosureGroupStyle = 'automatic';
export type SDKDropConfiguration = 'cancel' | 'forbidden' | 'copy' | 'move';
export type SDKDynamicTypeSize = 'xSmall' | 'small' | 'medium' | 'large' | 'xLarge' | 'xxLarge' | 'xxxLarge' | 'accessibility1' | 'accessibility2' | 'accessibility3' | 'accessibility4' | 'accessibility5';
export type SDKEdgesIgnoringSafeArea = 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
export type SDKEnvironmentAllowedDynamicRange = 'standard' | 'constrainedHigh' | 'high';
export type SDKEnvironmentBackgroundMaterial = 'regular' | 'thick' | 'thin' | 'ultraThin' | 'ultraThick' | 'bar';
export type SDKEnvironmentBackgroundProminence = 'standard' | 'increased';
export type SDKEnvironmentBadgeProminence = 'decreased' | 'standard' | 'increased';
export type SDKEnvironmentCalendar = 'autoupdatingCurrent' | 'current';
export type SDKEnvironmentColorScheme = 'light' | 'dark';
export type SDKEnvironmentContentTransition = 'symbolEffect' | 'identity' | 'opacity' | 'interpolate';
export type SDKEnvironmentControlSize = 'mini' | 'small' | 'regular' | 'large' | 'extraLarge';
export type SDKEnvironmentDynamicTypeSize = 'xSmall' | 'small' | 'medium' | 'large' | 'xLarge' | 'xxLarge' | 'xxxLarge' | 'accessibility1' | 'accessibility2' | 'accessibility3' | 'accessibility4' | 'accessibility5';
export type SDKEnvironmentFont = 'largeTitle' | 'title' | 'title2' | 'title3' | 'headline' | 'subheadline' | 'body' | 'callout' | 'footnote' | 'caption' | 'caption2' | 'default';
export type SDKEnvironmentHeaderProminence = 'standard' | 'increased';
export type SDKEnvironmentHorizontalScrollBounceBehavior = 'automatic' | 'always' | 'basedOnSize';
export type SDKEnvironmentHorizontalScrollIndicatorVisibility = 'automatic' | 'visible' | 'hidden' | 'never';
export type SDKEnvironmentHorizontalSizeClass = 'compact' | 'regular';
export type SDKEnvironmentImageScale = 'small' | 'medium' | 'large';
export type SDKEnvironmentLabelsVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKEnvironmentLayoutDirection = 'leftToRight' | 'rightToLeft';
export type SDKEnvironmentLegibilityWeight = 'regular' | 'bold';
export type SDKEnvironmentLineHeight = 'variable' | 'normal' | 'tight' | 'loose';
export type SDKEnvironmentLocale = 'autoupdatingCurrent' | 'current';
export type SDKEnvironmentMaterialActiveAppearance = 'automatic' | 'active' | 'matchWindow';
export type SDKEnvironmentMenuIndicatorVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKEnvironmentMenuOrder = 'automatic' | 'priority' | 'fixed';
export type SDKEnvironmentMultilineTextAlignment = 'leading' | 'center' | 'trailing';
export type SDKEnvironmentRealityViewCameraControls = 'dolly' | 'none' | 'orbit' | 'pan' | 'tilt';
export type SDKEnvironmentRedactionReasons = 'placeholder' | 'privacy' | 'invalidated';
export type SDKEnvironmentScenePhase = 'background' | 'inactive' | 'active';
export type SDKEnvironmentScrollDismissesKeyboardMode = 'automatic' | 'immediately' | 'interactively' | 'never';
export type SDKEnvironmentSidebarRowSize = 'small' | 'medium' | 'large';
export type SDKEnvironmentSizeCategory = 'extraSmall' | 'small' | 'medium' | 'large' | 'extraLarge' | 'extraExtraLarge' | 'extraExtraExtraLarge' | 'accessibilityMedium' | 'accessibilityLarge' | 'accessibilityExtraLarge' | 'accessibilityExtraExtraLarge' | 'accessibilityExtraExtraExtraLarge';
export type SDKEnvironmentSymbolColorRenderingMode = 'flat' | 'gradient';
export type SDKEnvironmentSymbolRenderingMode = 'monochrome' | 'multicolor' | 'hierarchical' | 'palette';
export type SDKEnvironmentSymbolVariableValueMode = 'color' | 'draw';
export type SDKEnvironmentSymbolVariants = 'none' | 'circle' | 'square' | 'rectangle' | 'fill' | 'slash';
export type SDKEnvironmentTextCase = 'uppercase' | 'lowercase';
export type SDKEnvironmentTextSelectionAffinity = 'automatic' | 'upstream' | 'downstream';
export type SDKEnvironmentTimeZone = 'autoupdatingCurrent' | 'current' | 'gmt';
export type SDKEnvironmentTruncationMode = 'head' | 'tail' | 'middle';
export type SDKEnvironmentVerticalScrollBounceBehavior = 'automatic' | 'always' | 'basedOnSize';
export type SDKEnvironmentVerticalScrollIndicatorVisibility = 'automatic' | 'visible' | 'hidden' | 'never';
export type SDKEnvironmentVerticalSizeClass = 'compact' | 'regular';
export type SDKFileDialogBrowserOptions = 'enumeratePackages' | 'includeHiddenFiles' | 'displayFileExtensions';
export type SDKFont = 'largeTitle' | 'title' | 'title2' | 'title3' | 'headline' | 'subheadline' | 'body' | 'callout' | 'footnote' | 'caption' | 'caption2' | 'default';
export type SDKFontDesignWithOptionalDesign = 'default' | 'serif' | 'rounded' | 'monospaced';
export type SDKFontWeightWithOptionalWeight = 'ultraLight' | 'thin' | 'light' | 'regular' | 'medium' | 'semibold' | 'bold' | 'heavy' | 'black';
export type SDKFontWidth = 'compressed' | 'condensed' | 'standard' | 'expanded';
export type SDKForegroundColor = 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary';
export type SDKFormStyle = 'columns' | 'grouped' | 'automatic';
export type SDKGaugeStyle = 'accessoryCircularCapacity' | 'linearCapacity' | 'accessoryLinear' | 'accessoryLinearCapacity' | 'automatic' | 'accessoryCircular';
export type SDKGlassEffectTransition = 'matchedGeometry' | 'materialize' | 'identity';
export type SDKGlassEffectWithGlass = 'regular' | 'clear' | 'identity';
export type SDKGridCellAnchor = 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
export type SDKGridCellUnsizedAxes = 'horizontal' | 'vertical';
export type SDKGridColumnAlignment = 'leading' | 'center' | 'trailing' | 'listRowSeparatorLeading' | 'listRowSeparatorTrailing';
export type SDKGroupBoxStyle = 'automatic';
export type SDKHandlesGameControllerEvents = 'gamepad';
export type SDKHeaderProminence = 'standard' | 'increased';
export type SDKHoverEffectWithHoverEffect = 'automatic' | 'highlight' | 'lift';
export type SDKHoverEffectWithHoverEffectFromSwiftUICore = 'automatic' | 'highlight' | 'lift';
export type SDKHueRotation = 'zero';
export type SDKIgnoresSafeAreaWithSafeAreaRegions = 'container' | 'keyboard' | 'all';
export type SDKImageScale = 'small' | 'medium' | 'large';
export type SDKIndexViewStyle = 'page';
export type SDKKeyboardShortcutWithKeyboardShortcut = 'defaultAction' | 'cancelAction';
export type SDKKeyboardShortcutWithOptionalKeyboardShortcut = 'defaultAction' | 'cancelAction';
export type SDKKeyboardType = 'URL' | 'alphabet' | 'asciiCapable' | 'asciiCapableNumberPad' | 'decimalPad' | 'default' | 'emailAddress' | 'namePhonePad' | 'numberPad' | 'numbersAndPunctuation' | 'phonePad' | 'twitter' | 'webSearch';
export type SDKLabeledContentStyle = 'automatic';
export type SDKLabelStyle = 'automatic' | 'iconOnly' | 'titleAndIcon' | 'titleOnly';
export type SDKLabelsVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKLayoutDirectionBehavior = 'fixed' | 'mirrors';
export type SDKLineHeight = 'variable' | 'normal' | 'tight' | 'loose';
export type SDKListItemTintWithOptionalColor = 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary';
export type SDKListItemTintWithOptionalListItemTint = 'monochrome';
export type SDKListSectionIndexVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKListSectionSpacingWithListSectionSpacing = 'default' | 'compact';
export type SDKListStyle = 'automatic' | 'sidebar' | 'inset' | 'grouped' | 'insetGrouped' | 'plain';
export type SDKMapCameraKeyframeAnimator = 'distance' | 'heading' | 'pitch';
export type SDKMapControlVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKMapFeatureSelectionAccessory = 'automatic' | 'callout' | 'sheet' | 'caption';
export type SDKMapStyle = 'standard' | 'imagery' | 'hybrid';
export type SDKMaterialActiveAppearance = 'automatic' | 'active' | 'matchWindow';
export type SDKMenuActionDismissBehavior = 'automatic' | 'enabled' | 'disabled';
export type SDKMenuIndicator = 'automatic' | 'visible' | 'hidden';
export type SDKMenuOrder = 'automatic' | 'priority' | 'fixed';
export type SDKMenuStyle = 'button' | 'automatic' | 'borderlessButton';
export type SDKMultilineTextAlignmentWithStrategy = 'layoutBased' | 'writingDirectionBased' | 'default';
export type SDKMultilineTextAlignmentWithTextAlignment = 'leading' | 'center' | 'trailing';
export type SDKNavigationBarTitleDisplayMode = 'automatic' | 'inline' | 'large';
export type SDKNavigationLinkIndicatorVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKNavigationSplitViewStyle = 'balanced' | 'prominentDetail' | 'automatic';
export type SDKNavigationTransition = 'automatic' | 'crossFade';
export type SDKNavigationViewStyle = 'columns' | 'automatic' | 'stack';
export type SDKOnKeyPress = 'handled' | 'ignored';
export type SDKOnScrollPhaseChange = 'idle' | 'tracking' | 'interacting' | 'decelerating' | 'animating';
export type SDKPaddingWithSet = 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
export type SDKPaletteSelectionEffect = 'automatic' | 'custom';
export type SDKPayLaterViewAction = 'learnMore' | 'calculator';
export type SDKPayLaterViewDisplayStyle = 'standard' | 'badge' | 'checkout' | 'price';
export type SDKPayWithApplePayButtonStyle = 'white' | 'whiteOutline' | 'black' | 'automatic';
export type SDKPersistentSystemOverlays = 'automatic' | 'visible' | 'hidden';
export type SDKPhotosPickerDisabledCapabilities = 'collectionNavigation' | 'search' | 'selectionActions' | 'sensitivityAnalysisIntervention' | 'stagingArea';
export type SDKPhotosPickerMetadataOptions = 'removeCaptions' | 'removeLocation';
export type SDKPhotosPickerStyle = 'presentation' | 'inline' | 'compact';
export type SDKPickerStyle = 'wheel' | 'inline' | 'automatic' | 'segmented' | 'tabs' | 'palette' | 'navigationLink' | 'menu';
export type SDKPreferencePreferredColorScheme = 'light' | 'dark';
export type SDKPreferredColorScheme = 'light' | 'dark';
export type SDKPresentationBackground = 'placeholder' | 'link' | 'selection' | 'windowBackground' | 'fill' | 'regularMaterial' | 'thickMaterial' | 'thinMaterial' | 'ultraThinMaterial' | 'ultraThickMaterial' | 'bar' | 'primary' | 'secondary' | 'tertiary' | 'quaternary' | 'quinary' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'separator' | 'background' | 'foreground' | 'tint';
export type SDKPresentationBackgroundInteraction = 'automatic' | 'enabled' | 'disabled';
export type SDKPresentationCompactAdaptationWithPresentationAdaptation = 'automatic' | 'none' | 'popover' | 'sheet' | 'fullScreenCover';
export type SDKPresentationContentInteraction = 'automatic' | 'resizes' | 'scrolls';
export type SDKPresentationDetents = 'medium' | 'large';
export type SDKPresentationDragIndicator = 'automatic' | 'visible' | 'hidden';
export type SDKPresentationPlacement = 'automatic' | 'leading' | 'center' | 'trailing';
export type SDKPresentationSizing = 'form' | 'page' | 'fitted' | 'automatic';
export type SDKPreviewInterfaceOrientation = 'portrait' | 'portraitUpsideDown' | 'landscapeLeft' | 'landscapeRight';
export type SDKPreviewLayout = 'device' | 'sizeThatFits';
export type SDKProductDescription = 'automatic' | 'visible' | 'hidden';
export type SDKProductViewStyle = 'automatic' | 'regular' | 'large' | 'compact';
export type SDKProgressViewStyle = 'linear' | 'circular' | 'automatic';
export type SDKRealityViewCameraControls = 'dolly' | 'none' | 'orbit' | 'pan' | 'tilt';
export type SDKRealityViewLayoutBehavior = 'flexible' | 'centered' | 'fixedSize';
export type SDKRedacted = 'placeholder' | 'privacy' | 'invalidated';
export type SDKSafeAreaPaddingWithSet = 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
export type SDKScenePaddingWithSet = 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
export type SDKScrollContentBackground = 'automatic' | 'visible' | 'hidden';
export type SDKScrollDismissesKeyboard = 'automatic' | 'immediately' | 'interactively' | 'never';
export type SDKScrollTargetBehavior = 'paging' | 'viewAligned';
export type SDKScrollTransition = 'opacity' | 'scaleEffect';
export type SDKSearchDictationBehavior = 'automatic';
export type SDKSearchPresentationToolbarBehavior = 'automatic' | 'avoidHidingContent';
export type SDKSearchToolbarBehavior = 'automatic' | 'minimize';
export type SDKShortcutsLinkStyle = 'automatic' | 'automaticOutline' | 'light' | 'lightOutline' | 'dark' | 'darkOutline';
export type SDKSignInWithAppleButtonStyle = 'black' | 'white' | 'whiteOutline';
export type SDKSiriTipViewStyle = 'automatic' | 'light' | 'dark';
export type SDKSliderThumbVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKSpringLoadingBehavior = 'automatic' | 'enabled' | 'disabled';
export type SDKSubmitLabel = 'done' | 'go' | 'send' | 'join' | 'route' | 'search' | 'return' | 'next' | 'continue';
export type SDKSubscriptionOfferViewStyle = 'automatic' | 'compact';
export type SDKSubscriptionStoreButtonLabel = 'automatic' | 'singleLine' | 'multiline' | 'action' | 'displayName' | 'price';
export type SDKSubscriptionStoreControlBackground = 'automatic' | 'gradientMaterial' | 'gradientMaterialOnScroll';
export type SDKSubscriptionStoreControlStyle = 'pagedProminentPicker' | 'pagedPicker' | 'automatic' | 'compactPicker' | 'prominentPicker' | 'picker' | 'buttons';
export type SDKSubscriptionStoreOptionGroupStyle = 'automatic' | 'tabs' | 'links';
export type SDKSubscriptionStorePickerItemBackground = 'placeholder' | 'link' | 'selection' | 'windowBackground' | 'fill' | 'regularMaterial' | 'thickMaterial' | 'thinMaterial' | 'ultraThinMaterial' | 'ultraThickMaterial' | 'bar' | 'primary' | 'secondary' | 'tertiary' | 'quaternary' | 'quinary' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'separator' | 'background' | 'foreground' | 'tint';
export type SDKSubscriptionStorePolicyForegroundStyle = 'placeholder' | 'link' | 'selection' | 'windowBackground' | 'fill' | 'regularMaterial' | 'thickMaterial' | 'thinMaterial' | 'ultraThinMaterial' | 'ultraThickMaterial' | 'bar' | 'primary' | 'secondary' | 'tertiary' | 'quaternary' | 'quinary' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'separator' | 'background' | 'foreground' | 'tint';
export type SDKSymbolColorRenderingMode = 'flat' | 'gradient';
export type SDKSymbolEffect = 'pulse' | 'bounce' | 'variableColor' | 'scale' | 'wiggle' | 'rotate' | 'breathe';
export type SDKSymbolRenderingMode = 'monochrome' | 'multicolor' | 'hierarchical' | 'palette';
export type SDKSymbolVariableValueMode = 'color' | 'draw';
export type SDKSymbolVariant = 'none' | 'circle' | 'square' | 'rectangle' | 'fill' | 'slash';
export type SDKTabBarMinimizeBehavior = 'automatic' | 'onScrollDown' | 'onScrollUp' | 'never';
export type SDKTableColumnHeaders = 'automatic' | 'visible' | 'hidden';
export type SDKTableStyle = 'inset' | 'automatic';
export type SDKTabViewSearchActivation = 'automatic' | 'searchTabSelection';
export type SDKTabViewStyle = 'sidebarAdaptable' | 'page' | 'tabBarOnly' | 'automatic';
export type SDKTextCase = 'uppercase' | 'lowercase';
export type SDKTextContentType = 'URL' | 'addressCity' | 'addressCityAndState' | 'addressState' | 'birthdate' | 'birthdateDay' | 'birthdateMonth' | 'birthdateYear' | 'cellularEID' | 'cellularIMEI' | 'cellularIMEI1' | 'cellularIMEI2' | 'cellularNAL' | 'countryName' | 'creditCardExpiration' | 'creditCardExpirationMonth' | 'creditCardExpirationYear' | 'creditCardFamilyName' | 'creditCardGivenName' | 'creditCardMiddleName' | 'creditCardName' | 'creditCardNumber' | 'creditCardSecurityCode' | 'creditCardType' | 'dateTime' | 'emailAddress' | 'familyName' | 'flightNumber' | 'fullStreetAddress' | 'givenName' | 'jobTitle' | 'location' | 'middleName' | 'name' | 'namePrefix' | 'nameSuffix' | 'newPassword' | 'nickname' | 'oneTimeCode' | 'organizationName' | 'password' | 'postalCode' | 'shipmentTrackingNumber' | 'streetAddressLine1' | 'streetAddressLine2' | 'sublocality' | 'telephoneNumber' | 'username';
export type SDKTextEditorStyle = 'automatic' | 'plain';
export type SDKTextFieldStyle = 'automatic' | 'roundedBorder' | 'bordered' | 'plain';
export type SDKTextInputAutocapitalization = 'never' | 'words' | 'sentences' | 'characters';
export type SDKTextInputBorderShape = 'automatic' | 'capsule' | 'roundedRectangle';
export type SDKTextSelection = 'enabled' | 'disabled';
export type SDKTextSelectionAffinity = 'automatic' | 'upstream' | 'downstream';
export type SDKTintWithOptionalColor = 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary';
export type SDKToggleStyle = 'button' | 'automatic' | 'switch';
export type SDKToolbarRole = 'automatic' | 'navigationStack' | 'browser' | 'editor';
export type SDKToolbarTitleDisplayMode = 'automatic' | 'large' | 'inlineLarge' | 'inline';
export type SDKToolbarWithRemoving = 'sidebarToggle' | 'title' | 'search';
export type SDKTransformPreferencePreferredColorScheme = 'light' | 'dark';
export type SDKTransition = 'opacity' | 'slide' | 'identity' | 'scale';
export type SDKTruncationMode = 'head' | 'tail' | 'middle';
export type SDKVerifyIdentityWithWalletButtonStyle = 'black' | 'blackOutline';
export type SDKVisualEffect = 'opacity' | 'scaleEffect';
export type SDKWebViewBackForwardNavigationGestures = 'automatic' | 'enabled' | 'disabled';
export type SDKWebViewContentBackground = 'automatic' | 'visible' | 'hidden';
export type SDKWebViewElementFullscreenBehavior = 'automatic' | 'enabled' | 'disabled';
export type SDKWebViewLinkPreviews = 'automatic' | 'enabled' | 'disabled';
export type SDKWebViewMagnificationGestures = 'automatic' | 'enabled' | 'disabled';
export type SDKWebViewTextSelection = 'enabled' | 'disabled';
export type SDKWindowToolbarFullScreenVisibility = 'automatic';
export type SDKWritingDirection = 'layoutBased' | 'contentBased' | 'default';
export type SDKWritingToolsAffordanceVisibility = 'automatic' | 'visible' | 'hidden';
export type SDKWritingToolsBehavior = 'automatic' | 'complete' | 'limited' | 'disabled';
export type SDKAccessibilityTraitsRecord = Readonly<{
    kind: 'isButton' | 'isHeader' | 'isSelected' | 'isLink' | 'isSearchField' | 'isImage' | 'playsSound' | 'isKeyboardKey' | 'isStaticText' | 'isSummaryElement' | 'updatesFrequently' | 'startsMediaSession' | 'allowsDirectInteraction' | 'causesPageTurn' | 'isModal' | 'isToggle' | 'isTabBar';
    union?: SDKAccessibilityTraitsValue;
    intersection?: SDKAccessibilityTraitsValue;
    symmetricDifference?: SDKAccessibilityTraitsValue;
}>;
export type SDKAccessibilityTraitsValue = 'isButton' | 'isHeader' | 'isSelected' | 'isLink' | 'isSearchField' | 'isImage' | 'playsSound' | 'isKeyboardKey' | 'isStaticText' | 'isSummaryElement' | 'updatesFrequently' | 'startsMediaSession' | 'allowsDirectInteraction' | 'causesPageTurn' | 'isModal' | 'isToggle' | 'isTabBar' | SDKAccessibilityTraitsRecord;
export type SDKAngleRecord = Readonly<{
    kind: 'zero';
}> | Readonly<{
    kind: 'radians';
    radians: number;
}> | Readonly<{
    kind: 'degrees';
    degrees: number;
}>;
export type SDKAngleValue = 'zero' | SDKAngleRecord;
export type SDKAnimationRecord = Readonly<{
    kind: 'default' | 'interpolatingSpring' | 'spring' | 'interactiveSpring' | 'smooth' | 'snappy' | 'bouncy' | 'easeInOut' | 'easeIn' | 'easeOut' | 'linear';
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'timingCurve';
    curve: SDKUnitCurveValue;
    duration: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'spring';
    spring: SDKSpringValue;
    blendDuration?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'interpolatingSpring';
    spring: SDKSpringValue;
    initialVelocity?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'interpolatingSpring';
    mass?: number;
    stiffness: number;
    damping: number;
    initialVelocity?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'interpolatingSpring';
    duration?: number;
    bounce?: number;
    initialVelocity?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'spring';
    duration?: number;
    bounce?: number;
    blendDuration?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'spring';
    response?: number;
    dampingFraction?: number;
    blendDuration?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'interactiveSpring';
    response?: number;
    dampingFraction?: number;
    blendDuration?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'interactiveSpring';
    duration?: number;
    extraBounce?: number;
    blendDuration?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'smooth';
    duration?: number;
    extraBounce?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'snappy';
    duration?: number;
    extraBounce?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'bouncy';
    duration?: number;
    extraBounce?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'easeInOut';
    duration: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'easeIn';
    duration: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'easeOut';
    duration: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'linear';
    duration: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}> | Readonly<{
    kind: 'timingCurve';
    p1x: number;
    p1y: number;
    p2x: number;
    p2y: number;
    duration?: number;
    speed?: number;
    logicallyComplete?: number;
    delay?: number;
    repeatCount?: Readonly<{
        repeatCount: number;
        autoreverses?: boolean;
    }>;
    repeatForever?: Readonly<{
        autoreverses?: boolean;
    }>;
}>;
export type SDKAnimationValue = 'default' | 'interpolatingSpring' | 'spring' | 'interactiveSpring' | 'smooth' | 'snappy' | 'bouncy' | 'easeInOut' | 'easeIn' | 'easeOut' | 'linear' | SDKAnimationRecord;
export type SDKAnyTransitionRecord = Readonly<{
    kind: 'opacity' | 'slide' | 'identity' | 'scale';
    combined?: SDKAnyTransitionValue;
}> | Readonly<{
    kind: 'offset';
    x?: number;
    y?: number;
    combined?: SDKAnyTransitionValue;
}> | Readonly<{
    kind: 'move';
    edge: SDKEdgeValue;
    combined?: SDKAnyTransitionValue;
}> | Readonly<{
    kind: 'asymmetric';
    insertion: SDKAnyTransitionValue;
    removal: SDKAnyTransitionValue;
    combined?: SDKAnyTransitionValue;
}> | Readonly<{
    kind: 'push';
    from: SDKEdgeValue;
    combined?: SDKAnyTransitionValue;
}> | Readonly<{
    kind: 'scale';
    scale: number;
    anchor?: SDKUnitPointValue;
    combined?: SDKAnyTransitionValue;
}>;
export type SDKAnyTransitionValue = 'opacity' | 'slide' | 'identity' | 'scale' | SDKAnyTransitionRecord;
export type SDKAttributedStringLineHeightRecord = Readonly<{
    kind: 'variable' | 'normal' | 'tight' | 'loose';
}> | Readonly<{
    kind: 'multiple';
    factor: number;
}> | Readonly<{
    kind: 'leading';
    increase: number;
}> | Readonly<{
    kind: 'exact';
    points: number;
}>;
export type SDKAttributedStringLineHeightValue = 'variable' | 'normal' | 'tight' | 'loose' | SDKAttributedStringLineHeightRecord;
export type SDKButtonBorderShapeRecord = Readonly<{
    kind: 'automatic' | 'capsule' | 'roundedRectangle' | 'circle';
}> | Readonly<{
    kind: 'roundedRectangle';
    radius: number;
}>;
export type SDKButtonBorderShapeValue = 'automatic' | 'capsule' | 'roundedRectangle' | 'circle' | SDKButtonBorderShapeRecord;
export type SDKColorRecord = Readonly<{
    kind: 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary';
    exposureAdjust?: number;
    opacity?: number;
    mix?: Readonly<{
        with: SDKColorValue;
        by: number;
        in?: SDKGradientColorSpaceValue;
    }>;
}>;
export type SDKColorValue = 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary' | SDKColorRecord;
export type SDKContentTransitionRecord = Readonly<{
    kind: 'symbolEffect' | 'identity' | 'opacity' | 'interpolate';
}> | Readonly<{
    kind: 'numericText';
    countsDown?: boolean;
}> | Readonly<{
    kind: 'numericText';
    value: number;
}>;
export type SDKContentTransitionValue = 'symbolEffect' | 'identity' | 'opacity' | 'interpolate' | SDKContentTransitionRecord;
export type SDKCoordinateSpaceValue = 'global' | 'local';
export type SDKEdgeValue = 'top' | 'leading' | 'bottom' | 'trailing';
export type SDKFontRecord = Readonly<{
    kind: 'largeTitle' | 'title' | 'title2' | 'title3' | 'headline' | 'subheadline' | 'body' | 'callout' | 'footnote' | 'caption' | 'caption2' | 'default';
    monospacedDigit?: true;
    width?: SDKFontWidthValue;
    leading?: SDKFontLeadingValue;
    pointSize?: number;
    scaled?: number;
}> | Readonly<{
    kind: 'system';
    style: SDKFontTextStyleValue;
    design?: SDKFontDesignValue;
    monospacedDigit?: true;
    width?: SDKFontWidthValue;
    leading?: SDKFontLeadingValue;
    pointSize?: number;
    scaled?: number;
}> | Readonly<{
    kind: 'system';
    size: number;
    weight?: SDKFontWeightValue;
    design?: SDKFontDesignValue;
    monospacedDigit?: true;
    width?: SDKFontWidthValue;
    leading?: SDKFontLeadingValue;
    pointSize?: number;
    scaled?: number;
}>;
export type SDKFontValue = 'largeTitle' | 'title' | 'title2' | 'title3' | 'headline' | 'subheadline' | 'body' | 'callout' | 'footnote' | 'caption' | 'caption2' | 'default' | SDKFontRecord;
export type SDKFontDesignValue = 'default' | 'serif' | 'rounded' | 'monospaced';
export type SDKFontLeadingValue = 'standard' | 'tight' | 'loose';
export type SDKFontTextStyleValue = 'largeTitle' | 'title' | 'title2' | 'title3' | 'headline' | 'subheadline' | 'body' | 'callout' | 'footnote' | 'caption' | 'caption2';
export type SDKFontWeightValue = 'ultraLight' | 'thin' | 'light' | 'regular' | 'medium' | 'semibold' | 'bold' | 'heavy' | 'black';
export type SDKFontWidthValue = 'compressed' | 'condensed' | 'standard' | 'expanded';
export type SDKGlassRecord = Readonly<{
    kind: 'regular' | 'clear' | 'identity';
    interactive?: Readonly<{
        isEnabled?: boolean;
    }>;
}>;
export type SDKGlassValue = 'regular' | 'clear' | 'identity' | SDKGlassRecord;
export type SDKGradientColorSpaceValue = 'device' | 'perceptual';
export type SDKListItemTintRecord = Readonly<{
    kind: 'monochrome';
}> | Readonly<{
    kind: 'fixed';
    tint: SDKColorValue;
}> | Readonly<{
    kind: 'preferred';
    tint: SDKColorValue;
}>;
export type SDKListItemTintValue = 'monochrome' | SDKListItemTintRecord;
export type SDKListSectionSpacingRecord = Readonly<{
    kind: 'default' | 'compact';
}> | Readonly<{
    kind: 'custom';
    spacing: number;
}>;
export type SDKListSectionSpacingValue = 'default' | 'compact' | SDKListSectionSpacingRecord;
export type SDKMKPointOfInterestCategoryValue = 'airport' | 'airportTerminal' | 'amusementPark' | 'animalService' | 'aquarium' | 'atm' | 'automotiveDealership' | 'automotiveRepair' | 'bakery' | 'bank' | 'baseball' | 'basketball' | 'beach' | 'beauty' | 'bowling' | 'brewery' | 'cafe' | 'campground' | 'carRental' | 'castle' | 'commercialVehicleDealership' | 'conventionCenter' | 'distillery' | 'evCharger' | 'fairground' | 'fireStation' | 'fishing' | 'fitnessCenter' | 'foodMarket' | 'fortress' | 'gasStation' | 'goKart' | 'golf' | 'hiking' | 'hospital' | 'hotel' | 'informationBooth' | 'kayaking' | 'landmark' | 'laundry' | 'library' | 'mailbox' | 'marina' | 'miniGolf' | 'motorbikeDealership' | 'movieTheater' | 'museum' | 'musicVenue' | 'nationalMonument' | 'nationalPark' | 'nightlife' | 'park' | 'parking' | 'pharmacy' | 'picnicArea' | 'planetarium' | 'police' | 'postOffice' | 'publicTransport' | 'rangerStation' | 'restArea' | 'restaurant' | 'restroom' | 'rockClimbing' | 'rvPark' | 'scenicView' | 'school' | 'skatePark' | 'skating' | 'skiing' | 'soccer' | 'spa' | 'stadium' | 'store' | 'surfing' | 'swimming' | 'tennis' | 'theater' | 'ticketOffice' | 'university' | 'visitorCenter' | 'volleyball' | 'winery' | 'zoo';
export type SDKMapItemDetailSelectionAccessoryStyleRecord = Readonly<{
    kind: 'automatic' | 'callout' | 'sheet' | 'caption';
}> | Readonly<{
    kind: 'callout';
    style?: SDKMapItemDetailSelectionAccessoryStyleCalloutStyleValue;
}>;
export type SDKMapItemDetailSelectionAccessoryStyleValue = 'automatic' | 'callout' | 'sheet' | 'caption' | SDKMapItemDetailSelectionAccessoryStyleRecord;
export type SDKMapItemDetailSelectionAccessoryStyleCalloutStyleValue = 'automatic' | 'full' | 'compact';
export type SDKMapStyleRecord = Readonly<{
    kind: 'standard' | 'imagery' | 'hybrid';
}> | Readonly<{
    kind: 'standard';
    elevation?: SDKMapStyleElevationValue;
    emphasis?: SDKMapStyleStandardEmphasisValue;
    pointsOfInterest?: SDKPointOfInterestCategoriesValue;
    showsTraffic?: boolean;
}> | Readonly<{
    kind: 'imagery';
    elevation?: SDKMapStyleElevationValue;
}> | Readonly<{
    kind: 'hybrid';
    elevation?: SDKMapStyleElevationValue;
    pointsOfInterest?: SDKPointOfInterestCategoriesValue;
    showsTraffic?: boolean;
}>;
export type SDKMapStyleValue = 'standard' | 'imagery' | 'hybrid' | SDKMapStyleRecord;
export type SDKMapStyleElevationValue = 'automatic' | 'flat' | 'realistic';
export type SDKMapStyleStandardEmphasisValue = 'automatic' | 'muted';
export type SDKMaterialRecord = Readonly<{
    kind: 'regular' | 'thick' | 'thin' | 'ultraThin' | 'ultraThick' | 'bar';
    materialActiveAppearance?: SDKMaterialActiveAppearanceValue;
}>;
export type SDKMaterialValue = 'regular' | 'thick' | 'thin' | 'ultraThin' | 'ultraThick' | 'bar' | SDKMaterialRecord;
export type SDKMaterialActiveAppearanceValue = 'automatic' | 'active' | 'matchWindow';
export type SDKPageIndexViewStyleBackgroundDisplayModeValue = 'automatic' | 'interactive' | 'always' | 'never';
export type SDKPageTabViewStyleIndexDisplayModeValue = 'automatic' | 'always' | 'never';
export type SDKPaletteSelectionEffectRecord = Readonly<{
    kind: 'automatic' | 'custom';
}> | Readonly<{
    kind: 'symbolVariant';
    variant: SDKSymbolVariantsValue;
}>;
export type SDKPaletteSelectionEffectValue = 'automatic' | 'custom' | SDKPaletteSelectionEffectRecord;
export type SDKPointOfInterestCategoriesRecord = Readonly<{
    kind: 'all' | 'excludingAll';
}> | Readonly<{
    kind: 'including';
    categories: SDKMKPointOfInterestCategoryValue;
}> | Readonly<{
    kind: 'excluding';
    categories: SDKMKPointOfInterestCategoryValue;
}>;
export type SDKPointOfInterestCategoriesValue = 'all' | 'excludingAll' | SDKPointOfInterestCategoriesRecord;
export type SDKPresentationBackgroundInteractionRecord = Readonly<{
    kind: 'automatic' | 'enabled' | 'disabled';
}> | Readonly<{
    kind: 'enabled';
    upThrough: SDKPresentationDetentValue;
}>;
export type SDKPresentationBackgroundInteractionValue = 'automatic' | 'enabled' | 'disabled' | SDKPresentationBackgroundInteractionRecord;
export type SDKPresentationDetentRecord = Readonly<{
    kind: 'medium' | 'large';
}> | Readonly<{
    kind: 'fraction';
    fraction: number;
}> | Readonly<{
    kind: 'height';
    height: number;
}>;
export type SDKPresentationDetentValue = 'medium' | 'large' | SDKPresentationDetentRecord;
export type SDKSensoryFeedbackRecord = Readonly<{
    kind: 'success' | 'warning' | 'error' | 'selection' | 'increase' | 'decrease' | 'start' | 'stop' | 'alignment' | 'levelChange' | 'pathComplete' | 'impact';
}> | Readonly<{
    kind: 'impact';
    weight?: SDKSensoryFeedbackWeightValue;
    intensity?: number;
}> | Readonly<{
    kind: 'impact';
    flexibility: SDKSensoryFeedbackFlexibilityValue;
    intensity?: number;
}> | Readonly<{
    kind: 'selection';
    feedback: SDKSensoryFeedbackSelectionFeedbackValue;
}> | Readonly<{
    kind: 'press';
    feedback: SDKSensoryFeedbackPressFeedbackValue;
}> | Readonly<{
    kind: 'release';
    feedback: SDKSensoryFeedbackReleaseFeedbackValue;
}>;
export type SDKSensoryFeedbackValue = 'success' | 'warning' | 'error' | 'selection' | 'increase' | 'decrease' | 'start' | 'stop' | 'alignment' | 'levelChange' | 'pathComplete' | 'impact' | SDKSensoryFeedbackRecord;
export type SDKSensoryFeedbackFlexibilityValue = 'rigid' | 'solid' | 'soft';
export type SDKSensoryFeedbackPressFeedbackValue = 'button' | 'buttonIconOnly' | 'slider' | 'toggle' | 'tab';
export type SDKSensoryFeedbackReleaseFeedbackValue = 'slider';
export type SDKSensoryFeedbackSelectionFeedbackValue = 'maximum' | 'minimum' | 'on' | 'off';
export type SDKSensoryFeedbackWeightValue = 'light' | 'medium' | 'heavy';
export type SDKSpringRecord = Readonly<{
    kind: 'smooth' | 'snappy' | 'bouncy';
}> | Readonly<{
    kind: 'smooth';
    duration?: number;
    extraBounce?: number;
}> | Readonly<{
    kind: 'snappy';
    duration?: number;
    extraBounce?: number;
}> | Readonly<{
    kind: 'bouncy';
    duration?: number;
    extraBounce?: number;
}>;
export type SDKSpringValue = 'smooth' | 'snappy' | 'bouncy' | SDKSpringRecord;
export type SDKSymbolVariantsValue = 'none' | 'circle' | 'square' | 'rectangle' | 'fill' | 'slash';
export type SDKTextInputDictationActivationValue = 'onSelect' | 'onLook';
export type SDKTextInputDictationBehaviorRecord = Readonly<{
    kind: 'automatic';
}> | Readonly<{
    kind: 'inline';
    activation: SDKTextInputDictationActivationValue;
}>;
export type SDKTextInputDictationBehaviorValue = 'automatic' | SDKTextInputDictationBehaviorRecord;
export type SDKUnitCurveRecord = Readonly<{
    kind: 'easeInEaseOut' | 'easeInOut' | 'easeIn' | 'easeOut' | 'circularEaseIn' | 'circularEaseOut' | 'circularEaseInOut' | 'linear';
}> | Readonly<{
    kind: 'bezier';
    startControlPoint: SDKUnitPointValue;
    endControlPoint: SDKUnitPointValue;
}>;
export type SDKUnitCurveValue = 'easeInEaseOut' | 'easeInOut' | 'easeIn' | 'easeOut' | 'circularEaseIn' | 'circularEaseOut' | 'circularEaseInOut' | 'linear' | SDKUnitCurveRecord;
export type SDKUnitPointValue = 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
export interface OneNativeStyle {
    fontSize?: number | NativeState<number>;
    fontWeight?: string;
    fontDesign?: string;
    textStyle?: string;
    foregroundStyle?: ColorValue;
    tint?: ColorValue;
    background?: ColorValue;
    padding?: number | NativeState<number>;
    paddingTop?: number | NativeState<number>;
    paddingLeading?: number | NativeState<number>;
    paddingBottom?: number | NativeState<number>;
    paddingTrailing?: number | NativeState<number>;
    width?: number | NativeState<number>;
    height?: number | NativeState<number>;
    minWidth?: number | NativeState<number>;
    idealWidth?: number | NativeState<number>;
    maxWidth?: number | NativeState<number>;
    minHeight?: number | NativeState<number>;
    idealHeight?: number | NativeState<number>;
    maxHeight?: number | NativeState<number>;
    cornerRadius?: number | NativeState<number>;
    opacity?: number | NativeState<number>;
    borderColor?: ColorValue;
    borderWidth?: number | NativeState<number>;
    glassEffect?: GlassEffect;
    glassEffectInteractive?: boolean;
    glassEffectTint?: ColorValue;
    glassEffectShape?: GlassEffectShape;
    material?: Material;
    accentColor?: SDKAccentColor | SDKColorRecord | null;
    accessibilityAction?: () => void;
    accessibilityActionWithAppIntent?: string;
    accessibilityActivationPointWithActivationPointAndIsEnabled?: Readonly<{
        activationPoint: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
        isEnabled: boolean;
    }>;
    accessibilityActivationPointWithUnitPoint?: SDKAccessibilityActivationPointWithUnitPoint;
    accessibilityAddTraits?: SDKAccessibilityAddTraits | SDKAccessibilityTraitsRecord;
    accessibilityAdjustableAction?: (value: 'increment' | 'decrement') => void;
    accessibilityChartDescriptor?: Readonly<{
        title?: string;
        summary?: string;
        xAxis: Readonly<{
            title: string;
            range: readonly [number, number];
            gridlinePositions?: readonly number[];
        }>;
        yAxis?: Readonly<{
            title: string;
            range: readonly [number, number];
            gridlinePositions?: readonly number[];
        }>;
        series: readonly Readonly<{
            name: string;
            isContinuous: boolean;
            points: readonly Readonly<{
                x: number;
                y?: number;
                label?: string;
            }>[];
        }>[];
    }>;
    accessibilityCustomContent?: Readonly<{
        label: string;
        value: string;
    }>;
    accessibilityDefaultFocus?: boolean;
    accessibilityDirectTouch?: Readonly<{
        isDirectTouchArea: boolean;
        options: 'silentOnTouch' | 'requiresActivation';
    }>;
    accessibilityDragPointWithPointAndDescription?: Readonly<{
        point: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
        description: string;
    }>;
    accessibilityDragPointWithPointAndDescriptionAndIsEnabled?: Readonly<{
        point: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
        description: string;
        isEnabled: boolean;
    }>;
    accessibilityDropPointWithPointAndDescription?: Readonly<{
        point: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
        description: string;
    }>;
    accessibilityDropPointWithPointAndDescriptionAndIsEnabled?: Readonly<{
        point: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
        description: string;
        isEnabled: boolean;
    }>;
    accessibilityElement?: SDKAccessibilityElement;
    accessibilityFocused?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    accessibilityHeading?: SDKAccessibilityHeading;
    accessibilityHiddenWithBool?: boolean;
    accessibilityHiddenWithHiddenAndIsEnabled?: Readonly<{
        hidden: boolean;
        isEnabled: boolean;
    }>;
    accessibilityHintWithHintAndIsEnabled?: Readonly<{
        hint: string;
        isEnabled: boolean;
    }>;
    accessibilityHintWithText?: string;
    accessibilityIdentifierWithIdentifierAndIsEnabled?: Readonly<{
        identifier: string;
        isEnabled: boolean;
    }>;
    accessibilityIdentifierWithString?: string;
    accessibilityIgnoresInvertColors?: boolean;
    accessibilityInputLabels?: Readonly<{
        inputLabels: readonly string[];
        isEnabled: boolean;
    }>;
    accessibilityLabeledPair?: Readonly<{
        role: 'label' | 'content';
        id: string;
    }>;
    accessibilityLabelWithLabelAndIsEnabled?: Readonly<{
        label: string;
        isEnabled: boolean;
    }>;
    accessibilityLabelWithText?: string;
    accessibilityLinkedGroup?: Readonly<{
        id: string;
    }>;
    accessibilityRemoveTraits?: SDKAccessibilityRemoveTraits | SDKAccessibilityTraitsRecord;
    accessibilityRespondsToUserInteractionWithBool?: boolean;
    accessibilityRespondsToUserInteractionWithRespondsToUserInteractionAndIsEnabled?: Readonly<{
        respondsToUserInteraction: boolean;
        isEnabled: boolean;
    }>;
    accessibilityRotor?: Readonly<{
        rotorLabel: string;
        entries: readonly string[];
    }>;
    accessibilityRotorEntry?: Readonly<{
        id: string;
    }>;
    accessibilityScrollAction?: (value: 'top' | 'leading' | 'bottom' | 'trailing') => void;
    accessibilityScrollStatus?: Readonly<{
        status: string;
        isEnabled: boolean;
    }>;
    accessibilityShowsLargeContentViewer?: boolean;
    accessibilitySortPriority?: number | NativeState<number>;
    accessibilityTextContentType?: SDKAccessibilityTextContentType;
    accessibilityValueWithText?: string;
    accessibilityValueWithValueDescriptionAndIsEnabled?: Readonly<{
        valueDescription: string;
        isEnabled: boolean;
    }>;
    accessibilityWithActivationPoint?: SDKAccessibilityWithActivationPoint;
    accessibilityWithAddTraits?: SDKAccessibilityWithAddTraits | SDKAccessibilityTraitsRecord;
    accessibilityWithHidden?: boolean;
    accessibilityWithHint?: string;
    accessibilityWithIdentifier?: string;
    accessibilityWithLabel?: string;
    accessibilityWithRemoveTraits?: SDKAccessibilityWithRemoveTraits | SDKAccessibilityTraitsRecord;
    accessibilityWithSortPriority?: number | NativeState<number>;
    accessibilityWithValue?: string;
    accessibilityZoomAction?: (value: {
        direction: 'zoomIn' | 'zoomOut';
        location: {
            x: number;
            y: number;
        };
        point: {
            x: number;
            y: number;
        };
    }) => void;
    actionSheet?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        title: string;
    }>;
    addPassToWalletButtonStyle?: SDKAddPassToWalletButtonStyle;
    alert?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        title: string;
    }>;
    alignmentGuideWithHorizontalAlignment?: Readonly<{
        g: 'leading' | 'center' | 'trailing' | 'listRowSeparatorLeading' | 'listRowSeparatorTrailing';
        computeValue: number | NativeState<number>;
    }>;
    alignmentGuideWithVerticalAlignment?: Readonly<{
        g: 'top' | 'center' | 'bottom' | 'firstTextBaseline' | 'lastTextBaseline';
        computeValue: number | NativeState<number>;
    }>;
    allowedDynamicRange?: SDKAllowedDynamicRange | null;
    allowsHitTesting?: boolean;
    allowsTightening?: boolean;
    allowsWindowActivationEventsWithNoArguments?: boolean;
    allowsWindowActivationEventsWithOptionalBool?: boolean | null;
    anchorPreference?: (value: {
        origin: {
            x: number;
            y: number;
        };
        size: {
            width: number;
            height: number;
        };
    }) => void;
    animation?: SDKAnimation | SDKAnimationRecord | null;
    appEntityIdentifier?: string | null;
    appEntityUIElements?: string;
    appStoreMerchandising?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        kind: string;
    }>;
    appStoreOverlayWithAppClipConfiguration?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        position: 'bottom' | 'bottomRaised';
    }>;
    appStoreOverlayWithAppConfiguration?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        appIdentifier: string;
        position: 'bottom' | 'bottomRaised';
    }>;
    aspectRatio?: Readonly<{
        aspectRatio: number | NativeState<number> | null;
        contentMode: 'fit' | 'fill';
    }>;
    assistiveAccessNavigationIconWithImage?: string;
    assistiveAccessNavigationIconWithSystemImage?: string;
    asyncImageURLSession?: SDKAsyncImageURLSession;
    attributedTextFormattingDefinition?: string;
    autocapitalization?: SDKAutocapitalization;
    autocorrectionDisabled?: boolean;
    backgroundExtensionEffectWithIsEnabled?: boolean;
    backgroundExtensionEffectWithNoArguments?: boolean;
    backgroundStyle?: SDKBackgroundStyle;
    badgeProminence?: SDKBadgeProminence;
    badgeWithInt?: number;
    badgeWithOptionalText?: string | null;
    baselineOffset?: number | NativeState<number>;
    blendMode?: SDKBlendMode;
    blur?: Readonly<{
        radius: number | NativeState<number>;
        opaque: boolean;
    }>;
    bold?: boolean;
    brightness?: number | NativeState<number>;
    buttonBorderShape?: SDKButtonBorderShape | SDKButtonBorderShapeRecord;
    buttonRepeatBehavior?: SDKButtonRepeatBehavior;
    buttonSizing?: SDKButtonSizing;
    buttonStyle?: SDKButtonStyle;
    clipped?: boolean;
    clipShape?: SDKClipShape;
    colorEffect?: Readonly<{
        shader: string;
        isEnabled: boolean;
    }>;
    colorInvert?: boolean;
    colorMultiply?: SDKColorMultiply | SDKColorRecord;
    colorScheme?: SDKColorScheme;
    compositingGroup?: boolean;
    containerCornerOffset?: Readonly<{
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
        sizeToFit: boolean;
    }>;
    containerRelativeFrameWithAxesAndAlignment?: Readonly<{
        axes: 'horizontal' | 'vertical';
        alignment: 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing' | 'centerFirstTextBaseline' | 'centerLastTextBaseline' | 'leadingFirstTextBaseline' | 'leadingLastTextBaseline' | 'trailingFirstTextBaseline' | 'trailingLastTextBaseline';
    }>;
    containerRelativeFrameWithAxesAndCountAndSpanAndSpacingAndAlignment?: Readonly<{
        axes: 'horizontal' | 'vertical';
        count: number;
        span: number;
        spacing: number | NativeState<number>;
        alignment: 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing' | 'centerFirstTextBaseline' | 'centerLastTextBaseline' | 'leadingFirstTextBaseline' | 'leadingLastTextBaseline' | 'trailingFirstTextBaseline' | 'trailingLastTextBaseline';
    }>;
    containerShape?: SDKContainerShape;
    containerValue?: string;
    contentMarginsWithEdgesAndLengthAndPlacement?: Readonly<{
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
        length: number | NativeState<number> | null;
        placement: 'automatic' | 'scrollContent' | 'scrollIndicators';
    }>;
    contentMarginsWithLengthAndPlacement?: Readonly<{
        length: number | NativeState<number>;
        placement: 'automatic' | 'scrollContent' | 'scrollIndicators';
    }>;
    contentShape?: SDKContentShape;
    contentTransition?: SDKContentTransition | SDKContentTransitionRecord;
    contrast?: number | NativeState<number>;
    controlGroupStyle?: SDKControlGroupStyle;
    controlSize?: SDKControlSize;
    coordinateSpace?: string;
    copyable?: Readonly<{
        payload: readonly string[];
    }>;
    cornerRadiusWithRadiusAndAntialiased?: Readonly<{
        radius: number | NativeState<number>;
        antialiased: boolean;
    }>;
    currentEntitlementTask?: Readonly<{
        productID: string;
        onAction: (value: {
            case: 'loading';
            values: readonly [];
        } | {
            case: 'failure';
            values: readonly [string];
        } | {
            case: 'success';
            values: readonly [
                {
                    case: 'verified';
                    jwsRepresentation: string;
                    error: null;
                } | {
                    case: 'unverified';
                    jwsRepresentation: string;
                    error: string;
                } | null
            ];
        } | {
            case: 'unknown';
            values: readonly [];
        }) => void | Promise<void>;
    }>;
    cuttable?: Readonly<{
        items: readonly string[];
        onAction: () => void;
    }>;
    dataDetection?: boolean;
    datePickerStyle?: SDKDatePickerStyle;
    defaultAdaptableTabBarPlacement?: SDKDefaultAdaptableTabBarPlacement;
    defaultAppStorage?: SDKDefaultAppStorage;
    defaultFocus?: boolean;
    defaultHoverEffect?: SDKDefaultHoverEffect | null;
    defaultScrollAnchorWithAnchorAndRole?: Readonly<{
        anchor: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing' | null;
        role: 'initialOffset' | 'sizeChanges' | 'alignment';
    }>;
    defaultScrollAnchorWithOptionalUnitPoint?: SDKDefaultScrollAnchorWithOptionalUnitPoint | null;
    defaultTabBarPlacement?: SDKDefaultTabBarPlacement;
    defersSystemGestures?: SDKDefersSystemGestures;
    deleteDisabled?: boolean;
    dialogIcon?: string | null;
    dialogSuppressionToggle?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    dialogSuppressionToggleWithLabelAndIsSuppressed?: Readonly<{
        label: string;
        isSuppressed: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
    }>;
    disableAutocorrection?: boolean | null;
    disabled?: boolean;
    disclosureGroupStyle?: SDKDisclosureGroupStyle;
    distortionEffect?: Readonly<{
        shader: string;
        maxSampleOffset: Readonly<{
            width: number;
            height: number;
        }>;
        isEnabled: boolean;
    }>;
    documentLaunchSubtitle?: string;
    documentLaunchTitle?: string;
    dragConfiguration?: boolean;
    dragContainer?: boolean;
    dragContainerSelection?: readonly string[];
    draggable?: Readonly<{
        payload: string;
    }>;
    draggableWithContainerItemID?: string;
    drawingGroup?: Readonly<{
        opaque: boolean;
        colorMode: 'nonLinear' | 'linear' | 'extendedLinear';
    }>;
    dropConfiguration?: Readonly<{
        result: 'cancel' | 'forbidden' | 'copy' | 'move';
        onAction: (value: {
            itemsCount: number;
            suggestedOperations: {
                rawValue: number;
            };
            size: {
                width: number;
                height: number;
            };
            location: {
                x: number;
                y: number;
            };
        }) => void;
    }>;
    dropDestination?: (value: {
        items: readonly string[];
        session: {
            itemsCount: number;
            suggestedOperations: {
                rawValue: number;
            };
            size: {
                width: number;
                height: number;
            };
            location: {
                x: number;
                y: number;
            };
        };
    }) => void;
    dynamicTypeSize?: SDKDynamicTypeSize;
    edgesIgnoringSafeArea?: SDKEdgesIgnoringSafeArea;
    environment?: string;
    environmentAccessibilityEnabled?: boolean;
    environmentAccessibilityPrefersCrossFadeTransitions?: boolean;
    environmentAllowedDynamicRange?: SDKEnvironmentAllowedDynamicRange | null;
    environmentAllowsTightening?: boolean;
    environmentAppearsActive?: boolean;
    environmentAutocorrectionDisabled?: boolean;
    environmentBackgroundMaterial?: SDKEnvironmentBackgroundMaterial | SDKMaterialRecord | null;
    environmentBackgroundProminence?: SDKEnvironmentBackgroundProminence;
    environmentBadgeProminence?: SDKEnvironmentBadgeProminence;
    environmentCalendar?: SDKEnvironmentCalendar;
    environmentColorScheme?: SDKEnvironmentColorScheme;
    environmentContentTransition?: SDKEnvironmentContentTransition | SDKContentTransitionRecord;
    environmentContentTransitionAddsDrawingGroup?: boolean;
    environmentControlSize?: SDKEnvironmentControlSize;
    environmentDefaultMinListHeaderHeight?: number | NativeState<number> | null;
    environmentDefaultMinListRowHeight?: number | NativeState<number>;
    environmentDisableAutocorrection?: boolean | null;
    environmentDisplayScale?: number | NativeState<number>;
    environmentDynamicTypeSize?: SDKEnvironmentDynamicTypeSize;
    environmentFont?: SDKEnvironmentFont | SDKFontRecord | null;
    environmentHeaderProminence?: SDKEnvironmentHeaderProminence;
    environmentHorizontalScrollBounceBehavior?: SDKEnvironmentHorizontalScrollBounceBehavior;
    environmentHorizontalScrollIndicatorVisibility?: SDKEnvironmentHorizontalScrollIndicatorVisibility;
    environmentHorizontalSizeClass?: SDKEnvironmentHorizontalSizeClass | null;
    environmentImageScale?: SDKEnvironmentImageScale;
    environmentIsEnabled?: boolean;
    environmentIsFocusEffectEnabled?: boolean;
    environmentIsHoverEffectEnabled?: boolean;
    environmentIsLuminanceReduced?: boolean;
    environmentIsSceneCaptured?: boolean;
    environmentIsScrollEnabled?: boolean;
    environmentLabelsVisibility?: SDKEnvironmentLabelsVisibility;
    environmentLayoutDirection?: SDKEnvironmentLayoutDirection;
    environmentLegibilityWeight?: SDKEnvironmentLegibilityWeight | null;
    environmentLineHeight?: SDKEnvironmentLineHeight | SDKAttributedStringLineHeightRecord | null;
    environmentLineLimit?: number | null;
    environmentLineSpacing?: number | NativeState<number>;
    environmentLocale?: SDKEnvironmentLocale;
    environmentMaterialActiveAppearance?: SDKEnvironmentMaterialActiveAppearance;
    environmentMenuIndicatorVisibility?: SDKEnvironmentMenuIndicatorVisibility;
    environmentMenuOrder?: SDKEnvironmentMenuOrder;
    environmentMinimumScaleFactor?: number | NativeState<number>;
    environmentMultilineTextAlignment?: SDKEnvironmentMultilineTextAlignment;
    environmentObject?: string;
    environmentRealityViewCameraControls?: SDKEnvironmentRealityViewCameraControls;
    environmentRedactionReasons?: SDKEnvironmentRedactionReasons;
    environmentScenePhase?: SDKEnvironmentScenePhase;
    environmentScrollDismissesKeyboardMode?: SDKEnvironmentScrollDismissesKeyboardMode;
    environmentSidebarRowSize?: SDKEnvironmentSidebarRowSize;
    environmentSizeCategory?: SDKEnvironmentSizeCategory;
    environmentSymbolColorRenderingMode?: SDKEnvironmentSymbolColorRenderingMode | null;
    environmentSymbolRenderingMode?: SDKEnvironmentSymbolRenderingMode | null;
    environmentSymbolVariableValueMode?: SDKEnvironmentSymbolVariableValueMode | null;
    environmentSymbolVariants?: SDKEnvironmentSymbolVariants;
    environmentSystemPrefersReducedResourceUsage?: boolean;
    environmentTextCase?: SDKEnvironmentTextCase | null;
    environmentTextSelectionAffinity?: SDKEnvironmentTextSelectionAffinity;
    environmentTimeZone?: SDKEnvironmentTimeZone;
    environmentTruncationMode?: SDKEnvironmentTruncationMode;
    environmentVerticalScrollBounceBehavior?: SDKEnvironmentVerticalScrollBounceBehavior;
    environmentVerticalScrollIndicatorVisibility?: SDKEnvironmentVerticalScrollIndicatorVisibility;
    environmentVerticalSizeClass?: SDKEnvironmentVerticalSizeClass | null;
    equatable?: string;
    fileDialogBrowserOptions?: SDKFileDialogBrowserOptions;
    fileDialogConfirmationLabel?: string | null;
    fileDialogCustomizationID?: string;
    fileDialogDefaultDirectory?: string | null;
    fileDialogImportsUnresolvedAliases?: boolean;
    fileDialogMessage?: string | null;
    fileDialogURLEnabled?: boolean;
    fileExporter?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        item: string | null;
        onCompletion: (result: Readonly<{
            success: string;
        } | {
            failure: string;
        }>) => void;
    }>;
    fileExporterFilenameLabel?: string | null;
    fileImporterWithIsPresentedAndAllowedContentTypesAndAllowsMultipleSelectionAndOnCompletion?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        allowedContentTypes: readonly string[];
        allowsMultipleSelection: boolean;
        onCompletion: (result: Readonly<{
            success: readonly string[];
        } | {
            failure: string;
        }>) => void;
    }>;
    fileImporterWithIsPresentedAndAllowedContentTypesAndOnCompletion?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        allowedContentTypes: readonly string[];
        onCompletion: (result: Readonly<{
            success: string;
        } | {
            failure: string;
        }>) => void;
    }>;
    fileMover?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        file: string | null;
        onCompletion: (result: Readonly<{
            success: string;
        } | {
            failure: string;
        }>) => void;
    }>;
    findDisabled?: boolean;
    findNavigator?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    fixedSizeWithHorizontalAndVertical?: Readonly<{
        horizontal: boolean;
        vertical: boolean;
    }>;
    fixedSizeWithNoArguments?: boolean;
    flipsForRightToLeftLayoutDirection?: boolean;
    focusableWithBool?: boolean;
    focusableWithIsFocusableAndInteractions?: Readonly<{
        isFocusable: boolean;
        interactions: 'activate' | 'edit' | 'automatic';
    }>;
    focused?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    focusedObject?: string;
    focusedSceneObject?: string;
    focusedSceneValue?: string;
    focusedValue?: string;
    focusEffectDisabled?: boolean;
    font?: SDKFont | SDKFontRecord | null;
    fontDesignWithOptionalDesign?: SDKFontDesignWithOptionalDesign | null;
    fontWeightWithOptionalWeight?: SDKFontWeightWithOptionalWeight | null;
    fontWidth?: SDKFontWidth | null;
    foregroundColor?: SDKForegroundColor | SDKColorRecord | null;
    formStyle?: SDKFormStyle;
    frameWithMinWidthAndIdealWidthAndMaxWidthAndMinHeightAndIdealHeightAndMaxHeightAndAlignment?: Readonly<{
        minWidth: number | NativeState<number> | null;
        idealWidth: number | NativeState<number> | null;
        maxWidth: number | NativeState<number> | null;
        minHeight: number | NativeState<number> | null;
        idealHeight: number | NativeState<number> | null;
        maxHeight: number | NativeState<number> | null;
        alignment: 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing' | 'centerFirstTextBaseline' | 'centerLastTextBaseline' | 'leadingFirstTextBaseline' | 'leadingLastTextBaseline' | 'trailingFirstTextBaseline' | 'trailingLastTextBaseline';
    }>;
    frameWithNoArguments?: boolean;
    frameWithWidthAndHeightAndAlignment?: Readonly<{
        width: number | NativeState<number> | null;
        height: number | NativeState<number> | null;
        alignment: 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing' | 'centerFirstTextBaseline' | 'centerLastTextBaseline' | 'leadingFirstTextBaseline' | 'leadingLastTextBaseline' | 'trailingFirstTextBaseline' | 'trailingLastTextBaseline';
    }>;
    gaugeStyle?: SDKGaugeStyle;
    geometryGroup?: boolean;
    gesture?: Readonly<{
        kind: 'drag';
        minimumDistance?: number;
        coordinateSpace?: SDKCoordinateSpaceValue;
        bind?: Readonly<{
            state: NativeState<number>;
            axis: 'x' | 'y';
            range?: readonly [min: number, max: number];
        }>;
        snap?: Readonly<{
            targets: readonly number[];
            animation: SDKAnimationValue;
        }>;
        onChanged?: (value: {
            location: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
            translation: {
                width: number;
                height: number;
            };
            velocity: {
                width: number;
                height: number;
            };
            predictedEndLocation: {
                x: number;
                y: number;
            };
            predictedEndTranslation: {
                width: number;
                height: number;
            };
        }) => void;
        onEnded: (value: {
            location: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
            translation: {
                width: number;
                height: number;
            };
            velocity: {
                width: number;
                height: number;
            };
            predictedEndLocation: {
                x: number;
                y: number;
            };
            predictedEndTranslation: {
                width: number;
                height: number;
            };
        } & Readonly<{
            snapTarget?: number;
        }>) => void;
    }> | Readonly<{
        kind: 'longPress';
        minimumDuration?: number;
        maximumDistance?: number;
        onChanged?: (value: boolean) => void;
        onEnded: (value: boolean) => void;
    }> | Readonly<{
        kind: 'magnify';
        minimumScaleDelta?: number;
        onChanged?: (value: {
            magnification: number;
            velocity: number;
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            magnification: number;
            velocity: number;
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'rotate';
        onChanged?: (value: {
            rotation: {
                radians: number;
            };
            velocity: {
                radians: number;
            };
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            rotation: {
                radians: number;
            };
            velocity: {
                radians: number;
            };
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'spatialTap';
        count?: number;
        coordinateSpace?: SDKCoordinateSpaceValue;
        onChanged?: (value: {
            location: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            location: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'tap';
        count?: number;
        onEnded: () => void;
    }>;
    gestureWithUITapRecognizer?: () => void;
    glassEffectID?: Readonly<{
        id: string | null;
    }>;
    glassEffectTransition?: SDKGlassEffectTransition;
    glassEffectUnion?: Readonly<{
        id: string | null;
    }>;
    glassEffectWithGlass?: SDKGlassEffectWithGlass | SDKGlassRecord;
    grayscale?: number | NativeState<number>;
    gridCellAnchor?: SDKGridCellAnchor;
    gridCellColumns?: number;
    gridCellUnsizedAxes?: SDKGridCellUnsizedAxes;
    gridColumnAlignment?: SDKGridColumnAlignment;
    groupBoxStyle?: SDKGroupBoxStyle;
    handGestureShortcut?: Readonly<{
        shortcut: 'primaryAction';
        isEnabled: boolean;
    }>;
    handlesExternalEvents?: Readonly<{
        preferring: readonly string[];
        allowing: readonly string[];
    }>;
    handlesGameControllerEvents?: SDKHandlesGameControllerEvents;
    headerProminence?: SDKHeaderProminence;
    help?: string;
    hidden?: boolean;
    highPriorityGesture?: Readonly<{
        kind: 'drag';
        minimumDistance?: number;
        coordinateSpace?: SDKCoordinateSpaceValue;
        bind?: Readonly<{
            state: NativeState<number>;
            axis: 'x' | 'y';
            range?: readonly [min: number, max: number];
        }>;
        snap?: Readonly<{
            targets: readonly number[];
            animation: SDKAnimationValue;
        }>;
        onChanged?: (value: {
            location: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
            translation: {
                width: number;
                height: number;
            };
            velocity: {
                width: number;
                height: number;
            };
            predictedEndLocation: {
                x: number;
                y: number;
            };
            predictedEndTranslation: {
                width: number;
                height: number;
            };
        }) => void;
        onEnded: (value: {
            location: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
            translation: {
                width: number;
                height: number;
            };
            velocity: {
                width: number;
                height: number;
            };
            predictedEndLocation: {
                x: number;
                y: number;
            };
            predictedEndTranslation: {
                width: number;
                height: number;
            };
        } & Readonly<{
            snapTarget?: number;
        }>) => void;
    }> | Readonly<{
        kind: 'longPress';
        minimumDuration?: number;
        maximumDistance?: number;
        onChanged?: (value: boolean) => void;
        onEnded: (value: boolean) => void;
    }> | Readonly<{
        kind: 'magnify';
        minimumScaleDelta?: number;
        onChanged?: (value: {
            magnification: number;
            velocity: number;
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            magnification: number;
            velocity: number;
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'rotate';
        onChanged?: (value: {
            rotation: {
                radians: number;
            };
            velocity: {
                radians: number;
            };
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            rotation: {
                radians: number;
            };
            velocity: {
                radians: number;
            };
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'spatialTap';
        count?: number;
        coordinateSpace?: SDKCoordinateSpaceValue;
        onChanged?: (value: {
            location: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            location: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'tap';
        count?: number;
        onEnded: () => void;
    }>;
    hoverEffectDisabled?: boolean;
    hoverEffectWithHoverEffect?: SDKHoverEffectWithHoverEffect;
    hoverEffectWithHoverEffectFromSwiftUICore?: SDKHoverEffectWithHoverEffectFromSwiftUICore;
    hueRotation?: SDKHueRotation | SDKAngleRecord;
    id?: string;
    ignoresSafeAreaWithRegionsAndEdgesAndAlignment?: Readonly<{
        regions: 'container' | 'keyboard' | 'all';
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
        alignment: 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing' | 'centerFirstTextBaseline' | 'centerLastTextBaseline' | 'leadingFirstTextBaseline' | 'leadingLastTextBaseline' | 'trailingFirstTextBaseline' | 'trailingLastTextBaseline' | null;
    }>;
    ignoresSafeAreaWithSafeAreaRegions?: SDKIgnoresSafeAreaWithSafeAreaRegions;
    imageScale?: SDKImageScale;
    inAppPurchaseOptions?: Readonly<{
        quantity?: number;
        simulatesAskToBuyInSandbox?: boolean;
        introductoryOfferEligibility?: string;
    }>;
    indexViewStyle?: SDKIndexViewStyle | Readonly<{
        kind: 'page';
    }> | Readonly<{
        kind: 'page';
        backgroundDisplayMode: SDKPageIndexViewStyleBackgroundDisplayModeValue;
    }>;
    inspectorColumnWidthWithCGFloat?: number | NativeState<number>;
    inspectorColumnWidthWithMinAndIdealAndMax?: Readonly<{
        min: number | NativeState<number> | null;
        ideal: number | NativeState<number>;
        max: number | NativeState<number> | null;
    }>;
    interactionActivityTrackingTag?: string;
    interactiveDismissDisabled?: boolean;
    invalidatableContent?: boolean;
    italic?: boolean;
    itemProvider?: string;
    kerning?: number | NativeState<number>;
    keyboardShortcutWithKeyAndModifiers?: Readonly<{
        key: 'upArrow' | 'downArrow' | 'leftArrow' | 'rightArrow' | 'escape' | 'delete' | 'deleteForward' | 'home' | 'end' | 'pageUp' | 'pageDown' | 'clear' | 'tab' | 'space' | 'return';
        modifiers: 'capsLock' | 'shift' | 'control' | 'option' | 'command' | 'numericPad' | 'function' | 'all';
    }>;
    keyboardShortcutWithKeyAndModifiersAndLocalization?: Readonly<{
        key: 'upArrow' | 'downArrow' | 'leftArrow' | 'rightArrow' | 'escape' | 'delete' | 'deleteForward' | 'home' | 'end' | 'pageUp' | 'pageDown' | 'clear' | 'tab' | 'space' | 'return';
        modifiers: 'capsLock' | 'shift' | 'control' | 'option' | 'command' | 'numericPad' | 'function' | 'all';
        localization: 'automatic' | 'withoutMirroring' | 'custom';
    }>;
    keyboardShortcutWithKeyboardShortcut?: SDKKeyboardShortcutWithKeyboardShortcut;
    keyboardShortcutWithOptionalKeyboardShortcut?: SDKKeyboardShortcutWithOptionalKeyboardShortcut | null;
    keyboardType?: SDKKeyboardType;
    keyframeAnimator?: Readonly<{
        effect: 'opacity' | 'scale' | 'blur';
        initialValue: number;
        frames: readonly Readonly<{
            value: number;
            duration: number;
        }>[];
        repeating?: boolean;
    }>;
    labeledContentStyle?: SDKLabeledContentStyle;
    labelIconToTitleSpacing?: number | NativeState<number>;
    labelReservedIconWidth?: number | NativeState<number>;
    labelsHidden?: boolean;
    labelStyle?: SDKLabelStyle;
    labelsVisibility?: SDKLabelsVisibility;
    layerEffect?: Readonly<{
        shader: string;
        maxSampleOffset: Readonly<{
            width: number;
            height: number;
        }>;
        isEnabled: boolean;
    }>;
    layoutDirectionBehavior?: SDKLayoutDirectionBehavior;
    layoutPriority?: number | NativeState<number>;
    layoutValue?: string;
    lineHeight?: SDKLineHeight | SDKAttributedStringLineHeightRecord | null;
    lineLimitWithClosedRange?: Readonly<{
        limit: Readonly<{
            lower: number;
            upper: number;
        }>;
    }>;
    lineLimitWithLimitAndReservesSpace?: Readonly<{
        limit: number;
        reservesSpace: boolean;
    }>;
    lineLimitWithOptionalInt?: number | null;
    lineLimitWithPartialRangeFrom?: Readonly<{
        limit: Readonly<{
            lower: number;
        }>;
    }>;
    lineLimitWithPartialRangeThrough?: Readonly<{
        limit: Readonly<{
            upper: number;
        }>;
    }>;
    lineSpacing?: number | NativeState<number>;
    listItemTintWithOptionalColor?: SDKListItemTintWithOptionalColor | SDKColorRecord | null;
    listItemTintWithOptionalListItemTint?: SDKListItemTintWithOptionalListItemTint | SDKListItemTintRecord | null;
    listRowInsets?: Readonly<{
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
        length: number | NativeState<number> | null;
    }>;
    listRowSeparator?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        edges: 'top' | 'bottom' | 'all';
    }>;
    listRowSeparatorTint?: Readonly<{
        color: 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary' | SDKColorRecord | null;
        edges: 'top' | 'bottom' | 'all';
    }>;
    listRowSpacing?: number | NativeState<number> | null;
    listSectionIndexVisibility?: SDKListSectionIndexVisibility;
    listSectionMargins?: Readonly<{
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
        length: number | NativeState<number> | null;
    }>;
    listSectionSeparator?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        edges: 'top' | 'bottom' | 'all';
    }>;
    listSectionSeparatorTint?: Readonly<{
        color: 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary' | SDKColorRecord | null;
        edges: 'top' | 'bottom' | 'all';
    }>;
    listSectionSpacingWithCGFloat?: number | NativeState<number>;
    listSectionSpacingWithListSectionSpacing?: SDKListSectionSpacingWithListSectionSpacing | SDKListSectionSpacingRecord;
    listStyle?: SDKListStyle;
    lookAroundViewer?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        latitude: number;
        longitude: number;
    }>;
    luminanceToAlpha?: boolean;
    manageSubscriptionsSheet?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    manageSubscriptionsSheetWithIsPresentedAndSubscriptionGroupID?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        subscriptionGroupID: string;
    }>;
    mapCameraKeyframeAnimator?: Readonly<{
        trigger: string;
        property: 'distance' | 'heading' | 'pitch';
        frames: readonly Readonly<{
            value: number;
            duration: number;
        }>[];
    }>;
    mapControlVisibility?: SDKMapControlVisibility;
    mapFeatureSelectionAccessory?: SDKMapFeatureSelectionAccessory | SDKMapItemDetailSelectionAccessoryStyleRecord | null;
    mapFeatureSelectionContent?: string;
    mapFeatureSelectionDisabled?: boolean;
    mapItemDetailPopoverWithCurrentLocation?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
    }>;
    mapItemDetailPopoverWithCurrentLocationAndArrowEdge?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        arrowEdge: 'top' | 'leading' | 'bottom' | 'trailing';
    }>;
    mapItemDetailSheetWithCurrentLocation?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
    }>;
    mapScope?: boolean;
    mapStyle?: SDKMapStyle | SDKMapStyleRecord;
    matchedGeometryEffect?: Readonly<{
        id: string;
    }>;
    matchedTransitionSource?: Readonly<{
        id: string;
    }>;
    materialActiveAppearance?: SDKMaterialActiveAppearance;
    menuActionDismissBehavior?: SDKMenuActionDismissBehavior;
    menuIndicator?: SDKMenuIndicator;
    menuOrder?: SDKMenuOrder;
    menuStyle?: SDKMenuStyle;
    minimumScaleFactor?: number | NativeState<number>;
    modelContainer?: string;
    modelContext?: string;
    modifier?: string;
    monospaced?: boolean;
    monospacedDigit?: boolean;
    moveDisabled?: boolean;
    multilineTextAlignmentWithStrategy?: SDKMultilineTextAlignmentWithStrategy;
    multilineTextAlignmentWithTextAlignment?: SDKMultilineTextAlignmentWithTextAlignment;
    musicPickerWithMusicVideo?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        title?: string;
        onSelection: (id: string) => void;
    }>;
    musicPickerWithSong?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        title?: string;
        onSelection: (id: string) => void;
    }>;
    musicPickerWithTrack?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        title?: string;
        onSelection: (id: string) => void;
    }>;
    musicSubscriptionOffer?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    navigationBarBackButtonHidden?: boolean;
    navigationBarHidden?: boolean;
    navigationBarTitleDisplayMode?: SDKNavigationBarTitleDisplayMode;
    navigationBarTitleWithText?: string;
    navigationBarTitleWithTitleAndDisplayMode?: Readonly<{
        title: string;
        displayMode: 'automatic' | 'inline' | 'large';
    }>;
    navigationDocument?: string;
    navigationLinkIndicatorVisibility?: SDKNavigationLinkIndicatorVisibility;
    navigationSplitViewColumnWidthWithCGFloat?: number | NativeState<number>;
    navigationSplitViewColumnWidthWithMinAndIdealAndMax?: Readonly<{
        min: number | NativeState<number> | null;
        ideal: number | NativeState<number>;
        max: number | NativeState<number> | null;
    }>;
    navigationSplitViewStyle?: SDKNavigationSplitViewStyle;
    navigationSubtitle?: string;
    navigationTitleWithBindingString?: Readonly<{
        value: string;
        onChange: (value: string) => void;
    }>;
    navigationTitleWithText?: string;
    navigationTransition?: SDKNavigationTransition | Readonly<{
        kind: 'automatic' | 'crossFade';
    }> | Readonly<{
        kind: 'zoom';
        sourceID: string;
    }>;
    navigationViewStyle?: SDKNavigationViewStyle;
    offerCodeRedemption?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    offset?: Readonly<{
        x: number | NativeState<number>;
        y: number | NativeState<number>;
    }>;
    onAppear?: () => void;
    onAppIntentExecution?: string;
    onApplePayCouponCodeChange?: string;
    onApplePayPaymentMethodChange?: string;
    onApplePayShippingContactChange?: string;
    onApplePayShippingMethodChange?: string;
    onCameraCaptureEvent?: (value: {
        phase: 'began' | 'cancelled' | 'ended' | 'unknown';
    }) => void;
    onCameraCaptureEventWithIsEnabledAndDefaultSoundDisabledAndPrimaryActionAndSecondaryAction?: Readonly<{
        isEnabled: boolean;
        defaultSoundDisabled: boolean;
        primaryAction: (value: {
            phase: 'began' | 'cancelled' | 'ended' | 'unknown';
            shouldPlaySound: boolean;
        }) => void;
        secondaryAction: (value: {
            phase: 'began' | 'cancelled' | 'ended' | 'unknown';
            shouldPlaySound: boolean;
        }) => void;
    }>;
    onCameraCaptureEventWithIsEnabledAndPrimaryActionAndSecondaryAction?: Readonly<{
        isEnabled: boolean;
        primaryAction: (value: {
            phase: 'began' | 'cancelled' | 'ended' | 'unknown';
        }) => void;
        secondaryAction: (value: {
            phase: 'began' | 'cancelled' | 'ended' | 'unknown';
        }) => void;
    }>;
    onChange?: Readonly<{
        value: string;
        onChange: (value: string) => void;
    }>;
    onContinueUserActivity?: Readonly<{
        activityType: string;
        action: (value: {
            activityType: string;
            isEligibleForHandoff: boolean;
            isEligibleForPrediction: boolean;
            isEligibleForPublicIndexing: boolean;
            isEligibleForSearch: boolean;
            needsSave: boolean;
            supportsContinuationStreams: boolean;
            targetContentIdentifier: string | null;
            title: string | null;
        }) => void;
    }>;
    onContinuousHover?: (value: {
        case: 'active';
        values: readonly [{
            x: number;
            y: number;
        }];
    } | {
        case: 'ended';
        values: readonly [];
    }) => void;
    onDisappear?: () => void;
    onDrag?: string;
    onDragSessionUpdated?: (value: {
        location: {
            x: number;
            y: number;
        };
    }) => void;
    onDrop?: Readonly<{
        of: readonly string[];
        onDrop: (value: {
            type: string;
            data: string;
        }) => void;
    }>;
    onDropSessionUpdated?: (value: {
        itemsCount: number;
        suggestedOperations: {
            rawValue: number;
        };
        size: {
            width: number;
            height: number;
        };
        location: {
            x: number;
            y: number;
        };
    }) => void;
    onGeometryChangeWithSize?: (value: {
        oldValue: {
            width: number;
            height: number;
        };
        newValue: {
            width: number;
            height: number;
        };
    }) => void;
    onHover?: (value: boolean) => void;
    onInAppPurchaseCompletion?: (value: {
        value: {
            id: string;
            type: {
                rawValue: string;
            };
            displayName: string;
            description: string;
            displayPrice: string;
            isFamilyShareable: boolean;
        };
        result: {
            case: 'success';
            value: {
                case: 'success';
                values: readonly [
                    {
                        case: 'verified';
                        jwsRepresentation: string;
                        error: null;
                    } | {
                        case: 'unverified';
                        jwsRepresentation: string;
                        error: string;
                    }
                ];
            } | {
                case: 'userCancelled';
                values: readonly [];
            } | {
                case: 'pending';
                values: readonly [];
            } | {
                case: 'unknown';
                values: readonly [];
            };
        } | {
            case: 'failure';
            error: string;
        };
    }) => void | Promise<void>;
    onInAppPurchaseStart?: (value: {
        id: string;
        type: {
            rawValue: string;
        };
        displayName: string;
        description: string;
        displayPrice: string;
        isFamilyShareable: boolean;
    }) => void | Promise<void>;
    onInteractiveResizeChange?: (value: boolean) => void;
    onKeyPress?: Readonly<{
        result: 'handled' | 'ignored';
        onAction: (value: {
            characters: string;
            modifiers: {
                rawValue: number;
            };
        }) => void;
    }>;
    onLongPressGesture?: () => void;
    onMapCameraChange?: () => void;
    onMapCameraChangeWithEventStruct?: (value: {
        camera: {
            distance: number;
            heading: number;
            pitch: number;
        };
    }) => void;
    onOpenURLWithPerform?: (value: string) => void;
    onOpenURLWithPrefersInApp?: boolean;
    onPencilDoubleTap?: (value: {
        hoverPose: {
            location: {
                x: number;
                y: number;
            };
            anchor: {
                x: number;
                y: number;
            };
            zDistance: number;
            altitude: {
                radians: number;
            };
            azimuth: {
                radians: number;
            };
            roll: {
                radians: number;
            };
        } | null;
    }) => void;
    onPencilSqueeze?: (value: {
        case: 'active';
        values: readonly [
            {
                hoverPose: {
                    location: {
                        x: number;
                        y: number;
                    };
                    anchor: {
                        x: number;
                        y: number;
                    };
                    zDistance: number;
                    altitude: {
                        radians: number;
                    };
                    azimuth: {
                        radians: number;
                    };
                    roll: {
                        radians: number;
                    };
                } | null;
            }
        ];
    } | {
        case: 'ended';
        values: readonly [
            {
                hoverPose: {
                    location: {
                        x: number;
                        y: number;
                    };
                    anchor: {
                        x: number;
                        y: number;
                    };
                    zDistance: number;
                    altitude: {
                        radians: number;
                    };
                    azimuth: {
                        radians: number;
                    };
                    roll: {
                        radians: number;
                    };
                } | null;
            }
        ];
    } | {
        case: 'failed';
        values: readonly [];
    }) => void;
    onPreferenceChangePreferredColorScheme?: (value: 'light' | 'dark' | 'unknown' | null) => void;
    onReceive?: Readonly<{
        name: string;
        onAction: () => void;
    }>;
    onScrollGeometryChangeWithContainerSize?: (value: {
        oldValue: {
            width: number;
            height: number;
        };
        newValue: {
            width: number;
            height: number;
        };
    }) => void;
    onScrollGeometryChangeWithContentOffset?: (value: {
        oldValue: {
            x: number;
            y: number;
        };
        newValue: {
            x: number;
            y: number;
        };
    }) => void;
    onScrollGeometryChangeWithContentSize?: (value: {
        oldValue: {
            width: number;
            height: number;
        };
        newValue: {
            width: number;
            height: number;
        };
    }) => void;
    onScrollPhaseChange?: (oldValue: 'idle' | 'tracking' | 'interacting' | 'decelerating' | 'animating', newValue: 'idle' | 'tracking' | 'interacting' | 'decelerating' | 'animating') => void;
    onScrollTargetVisibilityChange?: (value: readonly string[]) => void;
    onScrollVisibilityChange?: (value: boolean) => void;
    onSubmit?: () => void;
    onTapGestureWithPerform?: (value: {
        x: number;
        y: number;
    }) => void;
    onTapGestureWithPerformFromSwiftUICore?: () => void;
    paddingWithSet?: SDKPaddingWithSet;
    paletteSelectionEffect?: SDKPaletteSelectionEffect | SDKPaletteSelectionEffectRecord;
    pasteDestination?: (value: readonly string[]) => void;
    payLaterViewAction?: SDKPayLaterViewAction;
    payLaterViewDisplayStyle?: SDKPayLaterViewDisplayStyle;
    payWithApplePayButtonDisableCardArt?: boolean;
    payWithApplePayButtonStyle?: SDKPayWithApplePayButtonStyle;
    persistentSystemOverlays?: SDKPersistentSystemOverlays;
    phaseAnimator?: Readonly<{
        effect: 'opacity' | 'scale' | 'blur';
        phases: readonly number[];
        duration: number;
    }>;
    photosPicker?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        onSelection: (url: string) => void;
        onError: (message: string) => void;
        onItemIdentifier?: (id: string) => void;
    }>;
    photosPickerAccessoryVisibility?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
    }>;
    photosPickerDisabledCapabilities?: SDKPhotosPickerDisabledCapabilities;
    photosPickerMetadataOptions?: SDKPhotosPickerMetadataOptions;
    photosPickerSearchText?: string | null;
    photosPickerStyle?: SDKPhotosPickerStyle;
    photosReferenceImageViewer?: Readonly<{
        fileURL: Readonly<{
            value: string | null;
            onChange: (value: string | null) => void;
        }>;
        onProcessingCompletion: (result: Readonly<{
            success: string;
        } | {
            failure: string;
        }>) => void;
    }>;
    photosSharedAlbumCreationSheet?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
    }>;
    photosSharedAlbumCustomizationSheet?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        albumIdentifier: string | null;
    }>;
    photosSharedAlbumPostingSheet?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        items: readonly string[];
    }>;
    pickerStyle?: SDKPickerStyle;
    position?: Readonly<{
        x: number | NativeState<number>;
        y: number | NativeState<number>;
    }>;
    postToPhotosSharedAlbumSheet?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        items: readonly string[];
    }>;
    preferencePreferredColorScheme?: SDKPreferencePreferredColorScheme | null;
    preferredColorScheme?: SDKPreferredColorScheme | null;
    preferredSubscriptionOffer?: string;
    preferredSubscriptionPricingTerms?: number;
    presentationBackground?: SDKPresentationBackground;
    presentationBackgroundInteraction?: SDKPresentationBackgroundInteraction | SDKPresentationBackgroundInteractionRecord;
    presentationCompactAdaptationWithHorizontalAdaptationAndVerticalAdaptation?: Readonly<{
        horizontalAdaptation: 'automatic' | 'none' | 'popover' | 'sheet' | 'fullScreenCover';
        verticalAdaptation: 'automatic' | 'none' | 'popover' | 'sheet' | 'fullScreenCover';
    }>;
    presentationCompactAdaptationWithPresentationAdaptation?: SDKPresentationCompactAdaptationWithPresentationAdaptation;
    presentationContentInteraction?: SDKPresentationContentInteraction;
    presentationCornerRadius?: number | NativeState<number> | null;
    presentationDetents?: readonly SDKPresentationDetents[];
    presentationDragIndicator?: SDKPresentationDragIndicator;
    presentationPlacement?: SDKPresentationPlacement;
    presentationSizing?: SDKPresentationSizing;
    previewContext?: Readonly<{
        family: 'systemSmall' | 'systemMedium' | 'systemLarge' | 'systemExtraLarge' | 'systemExtraLargePortrait' | 'accessoryCircular' | 'accessoryRectangular' | 'accessoryInline';
    }>;
    previewDevice?: string | null;
    previewDisplayName?: string | null;
    previewInterfaceOrientation?: SDKPreviewInterfaceOrientation;
    previewLayout?: SDKPreviewLayout;
    privacySensitive?: boolean;
    productDescription?: SDKProductDescription;
    productIconBorder?: boolean;
    productViewStyle?: SDKProductViewStyle;
    progressViewStyle?: SDKProgressViewStyle;
    projectionEffect?: Readonly<{
        transform: Readonly<{
            a: number;
            b: number;
            c: number;
            d: number;
            tx: number;
            ty: number;
        }>;
    }>;
    quickLookPreview?: Readonly<{
        value: string | null;
        onChange: (value: string | null) => void;
    }>;
    realityViewCameraControls?: SDKRealityViewCameraControls;
    realityViewLayoutBehavior?: SDKRealityViewLayoutBehavior;
    redacted?: SDKRedacted;
    refreshable?: () => void | Promise<void>;
    refundRequestSheet?: Readonly<{
        transactionID: string;
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
    }>;
    renameAction?: () => void;
    reorderContainer?: string;
    replaceDisabled?: boolean;
    rotation3DEffect?: Readonly<{
        angle: Readonly<{
            radians: number;
        }>;
        axis: Readonly<{
            x: number;
            y: number;
            z: number;
        }>;
        anchor: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
        anchorZ: number | NativeState<number>;
        perspective: number | NativeState<number>;
    }>;
    rotationEffect?: Readonly<{
        angle: 'zero' | SDKAngleRecord;
        anchor: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
    }>;
    safeAreaPaddingWithCGFloat?: number | NativeState<number>;
    safeAreaPaddingWithSet?: SDKSafeAreaPaddingWithSet;
    saturation?: number | NativeState<number>;
    scaledToFill?: boolean;
    scaledToFit?: boolean;
    scaleEffectWithSAndAnchor?: Readonly<{
        s: number | NativeState<number>;
        anchor: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
    }>;
    scaleEffectWithXAndYAndAnchor?: Readonly<{
        x: number | NativeState<number>;
        y: number | NativeState<number>;
        anchor: 'zero' | 'center' | 'leading' | 'trailing' | 'top' | 'bottom' | 'topLeading' | 'topTrailing' | 'bottomLeading' | 'bottomTrailing';
    }>;
    scenePaddingWithPaddingAndEdges?: Readonly<{
        padding: 'minimum';
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
    }>;
    scenePaddingWithSet?: SDKScenePaddingWithSet;
    scrollBounceBehavior?: Readonly<{
        behavior: 'automatic' | 'always' | 'basedOnSize';
        axes: 'horizontal' | 'vertical';
    }>;
    scrollClipDisabled?: boolean;
    scrollContentBackground?: SDKScrollContentBackground;
    scrollDisabled?: boolean;
    scrollDismissesKeyboard?: SDKScrollDismissesKeyboard;
    scrollEdgeEffectHidden?: Readonly<{
        hidden: boolean;
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
    }>;
    scrollEdgeEffectStyle?: Readonly<{
        style: 'automatic' | 'hard' | 'soft' | null;
        edges: 'top' | 'leading' | 'bottom' | 'trailing' | 'all' | 'horizontal' | 'vertical';
    }>;
    scrollIndicators?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden' | 'never';
        axes: 'horizontal' | 'vertical';
    }>;
    scrollIndicatorsFlash?: boolean;
    scrollPositionWithBindingPoint?: Readonly<{
        value: Readonly<{
            x: number;
            y: number;
        }> | null;
        onChange: (value: Readonly<{
            x: number;
            y: number;
        }> | null) => void;
    }>;
    scrollPositionWithId?: Readonly<{
        value: string | null;
        onChange: (value: string | null) => void;
    }>;
    scrollTargetBehavior?: SDKScrollTargetBehavior;
    scrollTargetLayout?: boolean;
    scrollTransition?: Readonly<{
        kind: 'opacity' | 'scaleEffect';
        value: number;
    }>;
    searchable?: Readonly<{
        value: string;
        onChange: (value: string) => void;
    }>;
    searchCompletion?: string;
    searchDictationBehavior?: SDKSearchDictationBehavior | SDKTextInputDictationBehaviorRecord;
    searchFocused?: Readonly<{
        value: boolean;
        onChange: (value: boolean) => void;
    }>;
    searchPresentationToolbarBehavior?: SDKSearchPresentationToolbarBehavior;
    searchSelection?: Readonly<{
        text: string;
        value: readonly (readonly [start: number, end: number])[] | null;
        onChange: (value: readonly (readonly [start: number, end: number])[] | null) => void;
    }>;
    searchSuggestions?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        placements: 'menu' | 'content';
    }>;
    searchToolbarBehavior?: SDKSearchToolbarBehavior;
    sectionIndexLabel?: string | null;
    selectionDisabled?: boolean;
    sensoryFeedback?: Readonly<{
        feedback: 'success' | 'warning' | 'error' | 'selection' | 'increase' | 'decrease' | 'start' | 'stop' | 'alignment' | 'levelChange' | 'pathComplete' | 'impact' | SDKSensoryFeedbackRecord;
        trigger: string;
    }>;
    shadow?: Readonly<{
        color: 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary' | SDKColorRecord;
        radius: number | NativeState<number>;
        x: number | NativeState<number>;
        y: number | NativeState<number>;
    }>;
    shortcutsLinkStyle?: SDKShortcutsLinkStyle;
    signInWithAppleButtonStyle?: SDKSignInWithAppleButtonStyle;
    simultaneousGesture?: Readonly<{
        kind: 'drag';
        minimumDistance?: number;
        coordinateSpace?: SDKCoordinateSpaceValue;
        bind?: Readonly<{
            state: NativeState<number>;
            axis: 'x' | 'y';
            range?: readonly [min: number, max: number];
        }>;
        snap?: Readonly<{
            targets: readonly number[];
            animation: SDKAnimationValue;
        }>;
        onChanged?: (value: {
            location: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
            translation: {
                width: number;
                height: number;
            };
            velocity: {
                width: number;
                height: number;
            };
            predictedEndLocation: {
                x: number;
                y: number;
            };
            predictedEndTranslation: {
                width: number;
                height: number;
            };
        }) => void;
        onEnded: (value: {
            location: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
            translation: {
                width: number;
                height: number;
            };
            velocity: {
                width: number;
                height: number;
            };
            predictedEndLocation: {
                x: number;
                y: number;
            };
            predictedEndTranslation: {
                width: number;
                height: number;
            };
        } & Readonly<{
            snapTarget?: number;
        }>) => void;
    }> | Readonly<{
        kind: 'longPress';
        minimumDuration?: number;
        maximumDistance?: number;
        onChanged?: (value: boolean) => void;
        onEnded: (value: boolean) => void;
    }> | Readonly<{
        kind: 'magnify';
        minimumScaleDelta?: number;
        onChanged?: (value: {
            magnification: number;
            velocity: number;
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            magnification: number;
            velocity: number;
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'rotate';
        onChanged?: (value: {
            rotation: {
                radians: number;
            };
            velocity: {
                radians: number;
            };
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            rotation: {
                radians: number;
            };
            velocity: {
                radians: number;
            };
            startAnchor: {
                x: number;
                y: number;
            };
            startLocation: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'spatialTap';
        count?: number;
        coordinateSpace?: SDKCoordinateSpaceValue;
        onChanged?: (value: {
            location: {
                x: number;
                y: number;
            };
        }) => void;
        onEnded: (value: {
            location: {
                x: number;
                y: number;
            };
        }) => void;
    }> | Readonly<{
        kind: 'tap';
        count?: number;
        onEnded: () => void;
    }>;
    siriTipViewStyle?: SDKSiriTipViewStyle;
    sliderThumbVisibility?: SDKSliderThumbVisibility;
    speechAdjustedPitch?: number | NativeState<number>;
    speechAlwaysIncludesPunctuation?: boolean;
    speechAnnouncementsQueued?: boolean;
    speechSpellsOutCharacters?: boolean;
    springLoadingBehavior?: SDKSpringLoadingBehavior;
    statusBar?: boolean;
    statusBarHidden?: boolean;
    storeButton?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        buttonKinds: 'restorePurchases' | 'cancellation' | 'redeemCode' | 'signIn' | 'policies';
    }>;
    storeProductsTask?: Readonly<{
        ids: readonly string[];
        onAction: (value: {
            case: 'loading';
            values: readonly [];
        } | {
            case: 'failure';
            values: readonly [string];
        } | {
            case: 'success';
            values: readonly [
                readonly {
                    id: string;
                    type: {
                        rawValue: string;
                    };
                    displayName: string;
                    description: string;
                    displayPrice: string;
                    isFamilyShareable: boolean;
                }[],
                readonly string[]
            ];
        } | {
            case: 'unknown';
            values: readonly [];
        }) => void | Promise<void>;
    }>;
    storeProductTask?: Readonly<{
        id: string;
        onAction: (value: {
            case: 'loading';
            values: readonly [];
        } | {
            case: 'unavailable';
            values: readonly [];
        } | {
            case: 'failure';
            values: readonly [string];
        } | {
            case: 'success';
            values: readonly [
                {
                    id: string;
                    type: {
                        rawValue: string;
                    };
                    displayName: string;
                    description: string;
                    displayPrice: string;
                    isFamilyShareable: boolean;
                }
            ];
        } | {
            case: 'unknown';
            values: readonly [];
        }) => void | Promise<void>;
    }>;
    strikethrough?: Readonly<{
        isActive: boolean;
        pattern: 'solid' | 'dot' | 'dash' | 'dashDot' | 'dashDotDot';
        color: 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary' | SDKColorRecord | null;
    }>;
    submitLabel?: SDKSubmitLabel;
    submitScope?: boolean;
    subscriptionIntroductoryOffer?: Readonly<{
        applyOffer: boolean;
        compactJWS: (value: {
            product: {
                id: string;
                type: {
                    rawValue: string;
                };
                displayName: string;
                description: string;
                displayPrice: string;
                isFamilyShareable: boolean;
            };
            subscriptionInfo: {
                subscriptionGroupID: string;
            };
        }) => string | Promise<string>;
    }>;
    subscriptionOfferViewButtonVisibility?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        buttonKinds: 'detailLink';
    }>;
    subscriptionOfferViewDetailAction?: () => void;
    subscriptionOfferViewStyle?: SDKSubscriptionOfferViewStyle;
    subscriptionPromotionalOffer?: Readonly<{
        offer: string;
        compactJWS: (value: {
            product: {
                id: string;
                type: {
                    rawValue: string;
                };
                displayName: string;
                description: string;
                displayPrice: string;
                isFamilyShareable: boolean;
            };
            subscriptionInfo: {
                subscriptionGroupID: string;
            };
            promotionalOffer: {
                id: string | null;
                type: {
                    rawValue: string;
                };
                displayPrice: string;
                periodCount: number;
                paymentMode: {
                    rawValue: string;
                };
            };
        }) => string | Promise<string>;
    }>;
    subscriptionStatusTask?: Readonly<{
        groupID: string;
        onAction: (value: {
            case: 'loading';
            values: readonly [];
        } | {
            case: 'failure';
            values: readonly [string];
        } | {
            case: 'success';
            values: readonly [
                readonly {
                    state: {
                        rawValue: number;
                    };
                    transaction: {
                        case: 'verified';
                        jwsRepresentation: string;
                        error: null;
                    } | {
                        case: 'unverified';
                        jwsRepresentation: string;
                        error: string;
                    };
                    renewalInfo: {
                        case: 'verified';
                        jwsRepresentation: string;
                        error: null;
                    } | {
                        case: 'unverified';
                        jwsRepresentation: string;
                        error: string;
                    };
                }[]
            ];
        } | {
            case: 'unknown';
            values: readonly [];
        }) => void | Promise<void>;
    }>;
    subscriptionStoreButtonLabel?: SDKSubscriptionStoreButtonLabel;
    subscriptionStoreControlBackground?: SDKSubscriptionStoreControlBackground;
    subscriptionStoreControlStyle?: SDKSubscriptionStoreControlStyle;
    subscriptionStoreOptionGroupStyle?: SDKSubscriptionStoreOptionGroupStyle;
    subscriptionStorePickerItemBackground?: SDKSubscriptionStorePickerItemBackground;
    subscriptionStorePolicyDestination?: Readonly<{
        url: string;
        button: 'termsOfService' | 'privacyPolicy';
    }>;
    subscriptionStorePolicyForegroundStyle?: SDKSubscriptionStorePolicyForegroundStyle;
    subscriptionStoreSignInAction?: () => void;
    swipeActionsContainer?: boolean;
    symbolColorRenderingMode?: SDKSymbolColorRenderingMode | null;
    symbolEffect?: SDKSymbolEffect;
    symbolEffectsRemoved?: boolean;
    symbolRenderingMode?: SDKSymbolRenderingMode | null;
    symbolVariableValueMode?: SDKSymbolVariableValueMode | null;
    symbolVariant?: SDKSymbolVariant;
    tabBarMinimizeBehavior?: SDKTabBarMinimizeBehavior;
    tableColumnHeaders?: SDKTableColumnHeaders;
    tableStyle?: SDKTableStyle;
    tabViewCustomization?: Readonly<{
        value: string | null;
        onChange: (value: string) => void;
    }>;
    tabViewSearchActivation?: SDKTabViewSearchActivation;
    tabViewStyle?: SDKTabViewStyle | Readonly<{
        kind: 'sidebarAdaptable' | 'page' | 'tabBarOnly' | 'automatic';
    }> | Readonly<{
        kind: 'page';
        indexDisplayMode: SDKPageTabViewStyleIndexDisplayModeValue;
    }>;
    tag?: string;
    task?: () => void | Promise<void>;
    textCase?: SDKTextCase | null;
    textContentType?: SDKTextContentType | null;
    textEditorStyle?: SDKTextEditorStyle;
    textFieldStyle?: SDKTextFieldStyle;
    textInputAutocapitalization?: SDKTextInputAutocapitalization | null;
    textInputBorderShape?: SDKTextInputBorderShape;
    textInputFormattingControlVisibility?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        placement: 'contextMenu' | 'inputAssistant' | 'all' | 'default';
    }>;
    textRenderer?: string;
    textScale?: Readonly<{
        scale: 'default' | 'secondary';
        isEnabled: boolean;
    }>;
    textSelection?: SDKTextSelection;
    textSelectionAffinity?: SDKTextSelectionAffinity;
    tintWithOptionalColor?: SDKTintWithOptionalColor | SDKColorRecord | null;
    toggleStyle?: SDKToggleStyle;
    toolbarBackground?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    toolbarBackgroundVisibility?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    toolbarColorScheme?: Readonly<{
        colorScheme: 'light' | 'dark' | null;
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    toolbarMinimizationBehavior?: Readonly<{
        behavior: 'automatic' | 'onScrollDown' | 'onScrollUp' | 'never';
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    toolbarMinimizationRestoration?: Readonly<{
        restoration: 'automatic' | 'atScrollEdge';
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    toolbarMinimizationSafeAreaAdjustment?: Readonly<{
        adjustment: 'automatic' | 'enabled' | 'disabled';
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    toolbarRole?: SDKToolbarRole;
    toolbarTitleDisplayMode?: SDKToolbarTitleDisplayMode;
    toolbarVisibility?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    toolbarWithRemoving?: SDKToolbarWithRemoving | null;
    toolbarWithVisibilityAndBars?: Readonly<{
        visibility: 'automatic' | 'visible' | 'hidden';
        bars: 'automatic' | 'bottomBar' | 'navigationBar' | 'tabBar' | 'statusBar';
    }>;
    tracking?: number | NativeState<number>;
    transaction?: Readonly<{
        transform: Readonly<{
            isContinuous?: boolean;
            scrollPositionUpdatePreservesVelocity?: boolean;
            disablesAnimations?: boolean;
            tracksVelocity?: boolean;
        }>;
    }>;
    transactionTask?: string;
    transformAnchorPreference?: (value: {
        origin: {
            x: number;
            y: number;
        };
        size: {
            width: number;
            height: number;
        };
    }) => void;
    transformEffect?: Readonly<{
        transform: Readonly<{
            a: number;
            b: number;
            c: number;
            d: number;
            tx: number;
            ty: number;
        }>;
    }>;
    transformEnvironmentAccessibilityEnabled?: boolean;
    transformEnvironmentAccessibilityPrefersCrossFadeTransitions?: boolean;
    transformEnvironmentAllowsTightening?: boolean;
    transformEnvironmentAppearsActive?: boolean;
    transformEnvironmentAutocorrectionDisabled?: boolean;
    transformEnvironmentContentTransitionAddsDrawingGroup?: boolean;
    transformEnvironmentDefaultMinListRowHeight?: number | NativeState<number>;
    transformEnvironmentDisplayScale?: number | NativeState<number>;
    transformEnvironmentIsEnabled?: boolean;
    transformEnvironmentIsFocusEffectEnabled?: boolean;
    transformEnvironmentIsHoverEffectEnabled?: boolean;
    transformEnvironmentIsLuminanceReduced?: boolean;
    transformEnvironmentIsSceneCaptured?: boolean;
    transformEnvironmentIsScrollEnabled?: boolean;
    transformEnvironmentLineSpacing?: number | NativeState<number>;
    transformEnvironmentMinimumScaleFactor?: number | NativeState<number>;
    transformEnvironmentSystemPrefersReducedResourceUsage?: boolean;
    transformPreferencePreferredColorScheme?: SDKTransformPreferencePreferredColorScheme | null;
    transition?: SDKTransition | SDKAnyTransitionRecord;
    translationPresentation?: Readonly<{
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
        text: string;
    }>;
    translationTask?: Readonly<{
        sourceText: string;
        onResult: (value: Readonly<{
            sourceText: string;
            targetText: string;
            error: null;
        }> | Readonly<{
            sourceText: null;
            targetText: null;
            error: string;
        }>) => void;
    }>;
    truncationMode?: SDKTruncationMode;
    typeSelectEquivalent?: string | null;
    typesettingLanguage?: Readonly<{
        language: 'automatic';
        isEnabled: boolean;
    }>;
    underline?: Readonly<{
        isActive: boolean;
        pattern: 'solid' | 'dot' | 'dash' | 'dashDot' | 'dashDotDot';
        color: 'accentColor' | 'red' | 'orange' | 'yellow' | 'green' | 'mint' | 'teal' | 'cyan' | 'blue' | 'indigo' | 'purple' | 'pink' | 'brown' | 'white' | 'gray' | 'black' | 'clear' | 'primary' | 'secondary' | SDKColorRecord | null;
    }>;
    unredacted?: boolean;
    userActivity?: Readonly<{
        activityType: string;
        isActive: boolean;
        update: Readonly<{
            isEligibleForHandoff?: boolean;
            isEligibleForPrediction?: boolean;
            isEligibleForPublicIndexing?: boolean;
            isEligibleForSearch?: boolean;
            needsSave?: boolean;
            supportsContinuationStreams?: boolean;
            targetContentIdentifier?: string | null;
            title?: string | null;
        }>;
    }>;
    verifyIdentityWithWalletButtonStyle?: SDKVerifyIdentityWithWalletButtonStyle;
    visualEffect?: Readonly<{
        kind: 'opacity' | 'scaleEffect';
        value: number;
    }>;
    webViewBackForwardNavigationGestures?: SDKWebViewBackForwardNavigationGestures;
    webViewContentBackground?: SDKWebViewContentBackground;
    webViewElementFullscreenBehavior?: SDKWebViewElementFullscreenBehavior;
    webViewLinkPreviews?: SDKWebViewLinkPreviews;
    webViewMagnificationGestures?: SDKWebViewMagnificationGestures;
    webViewOnScrollGeometryChangeWithContainerSize?: (value: {
        oldValue: {
            width: number;
            height: number;
        };
        newValue: {
            width: number;
            height: number;
        };
    }) => void;
    webViewOnScrollGeometryChangeWithContentOffset?: (value: {
        oldValue: {
            x: number;
            y: number;
        };
        newValue: {
            x: number;
            y: number;
        };
    }) => void;
    webViewOnScrollGeometryChangeWithContentSize?: (value: {
        oldValue: {
            width: number;
            height: number;
        };
        newValue: {
            width: number;
            height: number;
        };
    }) => void;
    webViewScrollPosition?: Readonly<{
        value: Readonly<{
            x: number;
            y: number;
        }> | null;
        onChange: (value: Readonly<{
            x: number;
            y: number;
        }> | null) => void;
    }>;
    webViewTextSelection?: SDKWebViewTextSelection;
    windowToolbarFullScreenVisibility?: SDKWindowToolbarFullScreenVisibility;
    workoutPreview?: Readonly<{
        workout: string;
        isPresented: Readonly<{
            value: boolean;
            onChange: (value: boolean) => void;
        }>;
    }>;
    writingDirection?: SDKWritingDirection;
    writingToolsAffordanceVisibility?: SDKWritingToolsAffordanceVisibility;
    writingToolsBehavior?: SDKWritingToolsBehavior;
    zIndex?: number | NativeState<number>;
}
export type OneNativeViewProps = Pick<ViewProps, 'accessibilityLabel' | 'accessibilityHint' | 'accessibilityValue' | 'testID' | 'style' | 'onLayout'> & {
    swiftStyle?: OneNativeStyle;
};
export type DialogAction = Readonly<{
    id: string;
    label: string;
    role?: Styles.ButtonRole;
}>;
export type MapMarker = Readonly<{
    id: string;
    label: string;
    latitude: number;
    longitude: number;
}>;
export type QuickLookItem = Readonly<{
    url: string;
    title?: string;
    sourceIdentifier?: string;
}>;
export interface PickerProps extends OneNativeViewProps {
    selection: string;
    onSelectionChange: (value: string) => void;
    revision?: number;
    label?: string;
}
export interface DatePickerProps extends OneNativeViewProps {
    selection: Date;
    onSelectionChange: (value: Date) => void;
    revision?: number;
    label?: string;
    in?: readonly [Date, Date];
    displayedComponents?: 'date' | 'hourAndMinute' | 'dateAndTime';
}
export interface ColorPickerProps extends OneNativeViewProps {
    selection: string;
    onSelectionChange: (value: string) => void;
    revision?: number;
    label?: string;
    supportsOpacity?: boolean;
}
export interface MultiDatePickerProps extends OneNativeViewProps {
    selection: readonly Date[];
    onSelectionChange: (value: readonly Date[]) => void;
    revision?: number;
    label?: string;
    in?: readonly [Date, Date];
}
export interface ToggleProps extends OneNativeViewProps {
    isOn: boolean | NativeState<boolean>;
    onIsOnChange: (value: boolean) => void;
    revision?: number;
    label?: string;
    systemImage?: SFSymbolName | '';
}
export interface SliderProps extends OneNativeViewProps {
    value: number | NativeState<number>;
    onValueChange: (value: number) => void;
    revision?: number;
    onEditingChanged?: (editing: boolean) => void;
    label?: string;
    in?: readonly [number, number];
    step?: number;
    minimumValueLabel?: string;
    maximumValueLabel?: string;
    minimumValueImage?: string;
    maximumValueImage?: string;
}
export interface StepperProps extends OneNativeViewProps {
    value: number | NativeState<number>;
    onValueChange: (value: number) => void;
    revision?: number;
    label?: string;
    in?: readonly [number, number];
    step?: number;
}
export interface PasteButtonProps extends OneNativeViewProps {
    onPaste?: (values: readonly string[]) => void;
}
export interface TextProps extends OneNativeViewProps {
    text?: string;
}
export interface LabelProps extends OneNativeViewProps {
    label?: string;
    systemImage?: SFSymbolName | '';
}
export interface ProgressViewProps extends OneNativeViewProps {
    label?: string;
    value?: number;
    total?: number;
}
export interface GaugeProps extends OneNativeViewProps {
    label?: string;
    value?: number;
    in?: readonly [number, number];
    currentValueLabel?: string;
    minimumValueLabel?: string;
    maximumValueLabel?: string;
}
export interface ImageProps extends OneNativeViewProps {
    systemName?: SFSymbolName | '';
    uri?: string;
    renderingMode?: 'original' | 'template';
    variableValue?: number;
    resizable?: boolean;
}
export interface ShareLinkProps extends OneNativeViewProps {
    label?: string;
    systemImage?: SFSymbolName | '';
    item?: string;
    itemType?: 'text' | 'url';
    subject?: string;
    message?: string;
}
export interface ContentUnavailableViewProps extends OneNativeViewProps {
    onAction?: (id: string) => void;
    title?: string;
    systemImage?: SFSymbolName | '';
    description?: string;
    actions: readonly DialogAction[];
}
export interface CircleProps extends OneNativeViewProps {
    fill?: ColorValue;
    strokeBorder?: ColorValue;
    lineWidth?: number;
}
export interface CapsuleProps extends OneNativeViewProps {
    fill?: ColorValue;
    strokeBorder?: ColorValue;
    lineWidth?: number;
}
export interface RectangleProps extends OneNativeViewProps {
    fill?: ColorValue;
    strokeBorder?: ColorValue;
    lineWidth?: number;
}
export interface RoundedRectangleProps extends OneNativeViewProps {
    fill?: ColorValue;
    strokeBorder?: ColorValue;
    lineWidth?: number;
    cornerRadius?: number;
}
export interface EllipseProps extends OneNativeViewProps {
    fill?: ColorValue;
    strokeBorder?: ColorValue;
    lineWidth?: number;
}
export interface UnevenRoundedRectangleProps extends OneNativeViewProps {
    fill?: ColorValue;
    strokeBorder?: ColorValue;
    lineWidth?: number;
    topLeadingRadius?: number;
    bottomLeadingRadius?: number;
    bottomTrailingRadius?: number;
    topTrailingRadius?: number;
}
export interface ConcentricRectangleProps extends OneNativeViewProps {
    fill?: ColorValue;
}
export interface LinearGradientProps extends OneNativeViewProps {
    colors: readonly string[];
    locations?: readonly number[];
    startPoint?: Readonly<{
        x: number;
        y: number;
    }>;
    endPoint?: Readonly<{
        x: number;
        y: number;
    }>;
}
export interface RadialGradientProps extends OneNativeViewProps {
    colors: readonly string[];
    center?: Readonly<{
        x: number;
        y: number;
    }>;
    startRadius?: number;
    endRadius: number;
}
export interface EllipticalGradientProps extends OneNativeViewProps {
    colors: readonly string[];
    center?: Readonly<{
        x: number;
        y: number;
    }>;
    startRadiusFraction?: number;
    endRadiusFraction?: number;
}
export interface AngularGradientProps extends OneNativeViewProps {
    colors: readonly string[];
    center?: Readonly<{
        x: number;
        y: number;
    }>;
    angle?: Readonly<{
        radians: number;
    }>;
}
export interface MeshGradientProps extends OneNativeViewProps {
    meshWidth: number;
    meshHeight: number;
    points: readonly Readonly<{
        x: number;
        y: number;
    }>[];
    colors: readonly string[];
    background?: string;
    smoothsColors?: boolean;
    colorSpace?: 'device' | 'perceptual';
}
export interface VideoPlayerProps extends OneNativeViewProps {
    onVideoReady?: (width: number, height: number) => void;
    onVideoError?: (message: string) => void;
    onFirstFrame?: () => void;
    onPlaybackStatus?: (state: string, positionMs: number, durationMs: number) => void;
    url?: string;
    autoplay?: boolean;
    contentFit?: 'native' | 'contain' | 'cover';
    command?: 'play' | 'pause' | 'seek' | '';
    commandRevision?: number;
    seekToMs?: number;
}
export interface LivePhotoViewProps extends OneNativeViewProps {
    onPlaybackState?: (state: string, errorCode: string) => void;
    assetIdentifier: string;
    autoplay?: boolean;
    command?: 'play' | 'stop' | '';
    commandRevision?: number;
}
export interface PhotosPickerProps extends OneNativeViewProps {
    onPick?: (url: string, index: number, count: number) => void;
    onPickItemIdentifier?: (itemIdentifier: string, index: number, count: number) => void;
    onPickError?: (message: string) => void;
    label?: string;
    systemImage?: SFSymbolName | '';
    maxSelectionCount?: number;
    selectionBehavior?: Styles.PhotosPickerSelectionBehavior;
    filter?: 'any' | 'images' | 'videos' | 'livePhotos' | 'screenshots' | 'screenRecordings' | 'slomoVideos' | 'timelapseVideos' | 'cinematicVideos' | 'depthEffectPhotos' | 'bursts' | 'panoramas';
    preferredItemEncoding?: Styles.EncodingDisambiguationPolicy;
}
export interface WebViewProps extends OneNativeViewProps {
    onNavigate?: (url: string) => void;
    onTitleChange?: (title: string) => void;
    onLoadingChange?: (loading: boolean, progress: number) => void;
    onLoadStart?: () => void;
    onLoadEnd?: () => void;
    onError?: (message: string) => void;
    onHttpError?: (statusCode: number) => void;
    onMessage?: (data: string) => void;
    onHistoryChange?: (canGoBack: boolean, canGoForward: boolean) => void;
    onProcessTerminate?: () => void;
    url?: string;
    html?: string;
    script?: string;
    command?: 'reload' | 'goBack' | 'goForward' | 'evaluate' | 'postMessage' | '';
    commandRevision?: number;
    commandValue?: string;
    limitsNavigationsToAppBoundDomains?: boolean;
    inlineMedia?: boolean;
    inspectable?: boolean;
    bounces?: boolean;
    backForwardNavigationGestures?: Styles.BackForwardNavigationGesturesBehavior | '';
    magnificationGestures?: Styles.MagnificationGesturesBehavior | '';
    linkPreviews?: Styles.LinkPreviewBehavior | '';
    elementFullscreen?: Styles.ElementFullscreenBehavior | '';
    contentBackground?: Styles.Visibility | '';
}
export type SignInWithAppleButtonCompletion = Readonly<{
    type: 'success';
    user: string;
    email: string;
    givenName: string;
    familyName: string;
    identityToken: string;
    authorizationCode: string;
}> | Readonly<{
    type: 'failed';
    message: string;
}> | Readonly<{
    type: 'cancelled';
}>;
export interface SignInWithAppleButtonProps extends OneNativeViewProps {
    onCompletion?: (completion: SignInWithAppleButtonCompletion) => void;
    requestedScopes?: readonly ('fullName' | 'email')[];
    nonce?: string;
    label?: 'signIn' | 'continue' | 'signUp';
}
export interface PayWithApplePayButtonProps extends OneNativeViewProps {
    onPress?: () => void;
    label?: Styles.PayWithApplePayButtonLabel;
}
export interface AddPassToWalletButtonProps extends OneNativeViewProps {
    onPress?: () => void;
}
export interface MapProps extends OneNativeViewProps {
    onRegionChange?: (latitude: number, longitude: number, distance: number) => void;
    latitude?: number;
    longitude?: number;
    distance?: number;
    markers: readonly MapMarker[];
}
export interface MapCompassProps extends OneNativeViewProps {
}
export interface MapPitchToggleProps extends OneNativeViewProps {
}
export interface MapUserLocationButtonProps extends OneNativeViewProps {
}
export interface TextFieldProps extends OneNativeViewProps {
    text: string | NativeState<string>;
    onTextChange: (value: string) => void;
    revision?: number;
    focused?: boolean;
    onFocusChange?: (focused: boolean) => void;
    focusRevision?: number;
    onSubmit?: () => void;
    label?: string;
    prompt?: string;
    axis?: Styles.Axis;
}
export interface SecureFieldProps extends OneNativeViewProps {
    text: string | NativeState<string>;
    onTextChange: (value: string) => void;
    revision?: number;
    focused?: boolean;
    onFocusChange?: (focused: boolean) => void;
    focusRevision?: number;
    onSubmit?: () => void;
    label?: string;
    prompt?: string;
}
export interface TextEditorProps extends OneNativeViewProps {
    text: string | NativeState<string>;
    onTextChange: (value: string) => void;
    revision?: number;
    focused?: boolean;
    onFocusChange?: (focused: boolean) => void;
    focusRevision?: number;
}
export interface AlertProps extends OneNativeViewProps {
    isPresented: boolean;
    onIsPresentedChange: (value: boolean) => void;
    revision?: number;
    onAction?: (id: string, presenting: string) => void;
    title?: string;
    message?: string;
    presenting?: string;
    actions: readonly DialogAction[];
}
export interface ConfirmationDialogProps extends OneNativeViewProps {
    isPresented: boolean;
    onIsPresentedChange: (value: boolean) => void;
    revision?: number;
    onAction?: (id: string, presenting: string) => void;
    title?: string;
    message?: string;
    presenting?: string;
    actions: readonly DialogAction[];
    titleVisibility?: Styles.Visibility;
}
export interface QuickLookProps extends OneNativeViewProps {
    isPresented: boolean;
    onIsPresentedChange: (value: boolean) => void;
    revision?: number;
    onError?: (message: string) => void;
    onIndexChange?: (index: number) => void;
    onNativeHandle?: NativeHandleCallback<UIViewController | QLPreviewController>;
    url?: string;
    items?: readonly QuickLookItem[];
    initialIndex?: number;
}
export type FileImporterCompletion = Readonly<{
    type: 'success';
    url: string;
    index: number;
    count: number;
}> | Readonly<{
    type: 'failed';
    message: string;
}> | Readonly<{
    type: 'cancelled';
}>;
export interface FileImporterProps extends OneNativeViewProps {
    isPresented: boolean;
    onIsPresentedChange: (value: boolean) => void;
    revision?: number;
    onCompletion?: (completion: FileImporterCompletion) => void;
    allowedContentTypes?: readonly string[];
    allowsMultipleSelection?: boolean;
}
export interface ChartProps extends OneNativeViewProps {
    data: readonly ChartDataPoint[];
    type?: ChartType;
    showGrid?: boolean;
    animate?: boolean;
    showLegend?: boolean;
    referenceLines?: readonly ChartDataPoint[];
    lineStyle?: LineChartStyle;
    pointStyle?: PointChartStyle;
    areaStyle?: AreaChartStyle;
    barStyle?: BarChartStyle;
    pieStyle?: PieChartStyle;
    rectangleStyle?: RectangleChartStyle;
    ruleStyle?: RuleChartStyle;
}
export interface AsyncImageProps extends OneNativeViewProps {
    url: string;
    scale?: number;
}
export interface EditButtonProps extends OneNativeViewProps {
}
export interface EmptyViewProps extends OneNativeViewProps {
}
export interface LocationButtonProps extends OneNativeViewProps {
    onAction?: () => void;
    title?: 'currentLocation' | 'sendCurrentLocation' | 'sendMyCurrentLocation' | 'shareCurrentLocation' | 'shareMyCurrentLocation' | '';
}
export interface ProductViewProps extends OneNativeViewProps {
    id: string;
    prefersPromotionalIcon?: boolean;
}
export interface RenameButtonProps extends OneNativeViewProps {
}
export interface ShortcutsLinkProps extends OneNativeViewProps {
    onAction?: () => void;
}
export interface StoreViewProps extends OneNativeViewProps {
    ids: readonly string[];
    prefersPromotionalIcon?: boolean;
}
export interface SubscriptionStoreViewProps extends OneNativeViewProps {
    groupID?: string;
    visibleRelationships?: 'current' | 'downgrade' | 'crossgrade' | 'upgrade' | 'all';
    productIDs?: readonly string[];
}
