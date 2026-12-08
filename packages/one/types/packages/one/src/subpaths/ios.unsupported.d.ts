import { CNContactStore, CNContactViewController, CNMutableContact } from "../platform/contact-ui/index.js";
import { DataScannerViewController } from "../platform/data-scanner/index.js";
import { MFMailComposeViewController, MFMessageComposeViewController } from "../platform/message-ui/index.js";
import { VNDocumentCameraViewController } from "../platform/vision-kit/index.js";
import type { presentAlert as nativePresentAlert } from "../platform/alert.ios.js";
export declare const iOS: Readonly<{
    DatePicker: (_props: import("../platform/types.js").DatePickerProps) => never;
    ColorPicker: (_props: import("../platform/types.js").ColorPickerProps) => never;
    MultiDatePicker: (_props: import("../platform/types.js").MultiDatePickerProps) => never;
    Toggle: (_props: import("../platform/types.js").ToggleProps) => never;
    Slider: (_props: import("../platform/types.js").SliderProps) => never;
    Stepper: (_props: import("../platform/types.js").StepperProps) => never;
    PasteButton: (_props: import("../platform/types.js").PasteButtonProps) => never;
    Text: (_props: import("../platform/types.js").TextProps) => never;
    Label: (_props: import("../platform/types.js").LabelProps) => never;
    ProgressView: (_props: import("../platform/types.js").ProgressViewProps) => never;
    Gauge: (_props: import("../platform/types.js").GaugeProps) => never;
    Image: (_props: import("../platform/types.js").ImageProps) => never;
    ShareLink: (_props: import("../platform/types.js").ShareLinkProps) => never;
    ContentUnavailableView: (_props: import("../platform/types.js").ContentUnavailableViewProps) => never;
    Circle: (_props: import("../platform/types.js").CircleProps) => never;
    Capsule: (_props: import("../platform/types.js").CapsuleProps) => never;
    Rectangle: (_props: import("../platform/types.js").RectangleProps) => never;
    RoundedRectangle: (_props: import("../platform/types.js").RoundedRectangleProps) => never;
    Ellipse: (_props: import("../platform/types.js").EllipseProps) => never;
    UnevenRoundedRectangle: (_props: import("../platform/types.js").UnevenRoundedRectangleProps) => never;
    ConcentricRectangle: (_props: import("../platform/types.js").ConcentricRectangleProps) => never;
    LinearGradient: (_props: import("../platform/types.js").LinearGradientProps) => never;
    RadialGradient: (_props: import("../platform/types.js").RadialGradientProps) => never;
    EllipticalGradient: (_props: import("../platform/types.js").EllipticalGradientProps) => never;
    AngularGradient: (_props: import("../platform/types.js").AngularGradientProps) => never;
    MeshGradient: (_props: import("../platform/types.js").MeshGradientProps) => never;
    VideoPlayer: (_props: import("../platform/types.js").VideoPlayerProps) => never;
    LivePhotoView: (_props: import("../platform/types.js").LivePhotoViewProps) => never;
    PhotosPicker: (_props: import("../platform/types.js").PhotosPickerProps) => never;
    WebView: (_props: import("../platform/types.js").WebViewProps) => never;
    SignInWithAppleButton: (_props: import("../platform/types.js").SignInWithAppleButtonProps) => never;
    PayWithApplePayButton: (_props: import("../platform/types.js").PayWithApplePayButtonProps) => never;
    AddPassToWalletButton: (_props: import("../platform/types.js").AddPassToWalletButtonProps) => never;
    MapCompass: (_props: import("../platform/types.js").MapCompassProps) => never;
    MapPitchToggle: (_props: import("../platform/types.js").MapPitchToggleProps) => never;
    MapUserLocationButton: (_props: import("../platform/types.js").MapUserLocationButtonProps) => never;
    TextField: (_props: import("../platform/types.js").TextFieldProps) => never;
    SecureField: (_props: import("../platform/types.js").SecureFieldProps) => never;
    TextEditor: (_props: import("../platform/types.js").TextEditorProps) => never;
    Alert: (_props: import("../platform/types.js").AlertProps) => never;
    ConfirmationDialog: (_props: import("../platform/types.js").ConfirmationDialogProps) => never;
    QuickLook: (_props: import("../platform/types.js").QuickLookProps) => never;
    FileImporter: (_props: import("../platform/types.js").FileImporterProps) => never;
    Chart: (_props: import("../platform/types.js").ChartProps) => never;
    AsyncImage: (_props: import("../platform/types.js").AsyncImageProps) => never;
    EditButton: (_props: import("../platform/types.js").EditButtonProps) => never;
    EmptyView: (_props: import("../platform/types.js").EmptyViewProps) => never;
    LocationButton: (_props: import("../platform/types.js").LocationButtonProps) => never;
    ProductView: (_props: import("../platform/types.js").ProductViewProps) => never;
    RenameButton: (_props: import("../platform/types.js").RenameButtonProps) => never;
    ShortcutsLink: (_props: import("../platform/types.js").ShortcutsLinkProps) => never;
    StoreView: (_props: import("../platform/types.js").StoreViewProps) => never;
    SubscriptionStoreView: (_props: import("../platform/types.js").SubscriptionStoreViewProps) => never;
    ArrangementView: (({ children, primary, secondary, leading, detail, style, testID, }: import("../platform/arrangementTypes.js").ArrangementViewProps) => import("react").JSX.Element) & {
        Primary: (_props: import("../platform/arrangementTypes.js").ArrangementPaneProps) => never;
        Secondary: (_props: import("../platform/arrangementTypes.js").ArrangementPaneProps) => never;
        Leading: (_props: import("../platform/arrangementTypes.js").ArrangementPaneProps) => never;
        Detail: (_props: import("../platform/arrangementTypes.js").ArrangementPaneProps) => never;
    };
    TabView: (_props: import("../platform/types.js").TabViewProps) => never;
    Tab: (_props: import("../platform/types.js").TabProps) => never;
    TabSection: (_props: import("../platform/types.js").TabSectionProps) => never;
    TabViewBottomAccessory: (_props: import("../platform/types.js").TabViewBottomAccessoryProps) => never;
    TabViewSlot: (_props: import("../platform/types.js").TabViewSlotProps) => never;
    Menu: (_props: import("../platform/types.js").MenuProps) => never;
    ContextMenu: (_props: import("../platform/types.js").ContextMenuProps) => never;
    Sheet: (_props: import("../platform/types.js").SheetProps) => never;
    FullScreenCover: (_props: import("../platform/types.js").FullScreenCoverProps) => never;
    Popover: (_props: import("../platform/types.js").PopoverProps) => never;
    HStack: (_props: import("../platform/types.js").HStackProps) => never;
    VStack: (_props: import("../platform/types.js").VStackProps) => never;
    ZStack: (_props: import("../platform/types.js").ZStackProps) => never;
    Form: (_props: import("../platform/types.js").FormProps) => never;
    Section: (_props: import("../platform/types.js").SectionProps) => never;
    GlassEffect: (_props: import("../platform/types.js").GlassEffectProps) => never;
    GlassEffectContainer: (_props: import("../platform/groupTypes.js").GlassEffectContainerProps) => never;
    GeometryReader: (_props: import("../platform/groupTypes.js").GeometryReaderProps) => never;
    TimelineView: (_props: import("../index.js").TimelineViewProps) => never;
    OutlineGroup: <Item extends object>(_props: import("../index.js").OutlineGroupProps<Item>) => never;
    Table: <Item extends object>(_props: import("../index.js").TableProps<Item>) => never;
    Canvas: (_props: import("../index.js").CanvasProps) => never;
    Angle: typeof import("../platform/canvas.js").Angle;
    Path: typeof import("../platform/canvas.js").Path;
    Shading: {
        color(color: import("../style/nativeStyleTypes.js").ColorValue): {
            kind: 'color';
            color: import("../style/nativeStyleTypes.js").ColorValue;
        } | {
            kind: 'linearGradient';
            gradient: import("../platform/canvas.js").Gradient;
            startPoint: import("../index.js").CanvasPoint;
            endPoint: import("../index.js").CanvasPoint;
        } | {
            kind: 'radialGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            startRadius: number;
            endRadius: number;
        } | {
            kind: 'conicGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            angle: import("../platform/canvas.js").Angle;
        };
        linearGradient(gradient: import("../platform/canvas.js").Gradient, startPoint: import("../index.js").CanvasPoint, endPoint: import("../index.js").CanvasPoint): {
            kind: 'color';
            color: import("../style/nativeStyleTypes.js").ColorValue;
        } | {
            kind: 'linearGradient';
            gradient: import("../platform/canvas.js").Gradient;
            startPoint: import("../index.js").CanvasPoint;
            endPoint: import("../index.js").CanvasPoint;
        } | {
            kind: 'radialGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            startRadius: number;
            endRadius: number;
        } | {
            kind: 'conicGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            angle: import("../platform/canvas.js").Angle;
        };
        radialGradient(gradient: import("../platform/canvas.js").Gradient, center: import("../index.js").CanvasPoint, startRadius: number, endRadius: number): {
            kind: 'color';
            color: import("../style/nativeStyleTypes.js").ColorValue;
        } | {
            kind: 'linearGradient';
            gradient: import("../platform/canvas.js").Gradient;
            startPoint: import("../index.js").CanvasPoint;
            endPoint: import("../index.js").CanvasPoint;
        } | {
            kind: 'radialGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            startRadius: number;
            endRadius: number;
        } | {
            kind: 'conicGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            angle: import("../platform/canvas.js").Angle;
        };
        conicGradient(gradient: import("../platform/canvas.js").Gradient, center: import("../index.js").CanvasPoint, angle_?: import("../platform/canvas.js").Angle): {
            kind: 'color';
            color: import("../style/nativeStyleTypes.js").ColorValue;
        } | {
            kind: 'linearGradient';
            gradient: import("../platform/canvas.js").Gradient;
            startPoint: import("../index.js").CanvasPoint;
            endPoint: import("../index.js").CanvasPoint;
        } | {
            kind: 'radialGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            startRadius: number;
            endRadius: number;
        } | {
            kind: 'conicGradient';
            gradient: import("../platform/canvas.js").Gradient;
            center: import("../index.js").CanvasPoint;
            angle: import("../platform/canvas.js").Angle;
        };
    };
    Gradient: typeof import("../platform/canvas.js").Gradient;
    LabeledContent: (_props: import("../platform/types.js").LabeledContentProps) => never;
    Button: (_props: import("../platform/types.js").ButtonProps) => never;
    Spacer: (_props: import("../platform/types.js").SpacerProps) => never;
    Slot: (_props: import("../platform/types.js").SlotProps) => never;
    List: (_props: import("../platform/listTypes.js").ListProps) => never;
    ScrollView: (_props: import("../platform/listTypes.js").ScrollViewProps) => never;
    ScrollViewReader: (_props: import("../index.js").ScrollViewReaderProps) => never;
    LazyVStack: (_props: import("../platform/listTypes.js").LazyVStackProps) => never;
    LazyHStack: (_props: import("../platform/listTypes.js").LazyHStackProps) => never;
    LazyVGrid: (_props: import("../platform/gridTypes.js").LazyVGridProps) => never;
    LazyHGrid: (_props: import("../platform/gridTypes.js").LazyHGridProps) => never;
    Grid: (_props: import("../platform/gridTypes.js").GridProps) => never;
    GridRow: (_props: import("../platform/gridTypes.js").GridRowProps) => never;
    ControlGroup: (_props: import("../platform/groupTypes.js").ControlGroupProps) => never;
    DisclosureGroup: (_props: import("../platform/groupTypes.js").DisclosureGroupProps) => never;
    Divider: (_props: import("../platform/groupTypes.js").DividerProps) => never;
    UIKitView: (_props: import("../platform/groupTypes.js").UIKitViewProps) => never;
    UIKitContent: (_props: import("../platform/groupTypes.js").UIKitContentProps) => never;
    collectionCellSource: (_view: import("../../native/apple/sdk/ios-types/UIKit.js").UICollectionView) => Promise<import("../../native/apple/sdk/ios-types/UIKit.js").UICollectionViewDiffableDataSource<number, number>>;
    tableCellSource: (_view: import("../../native/apple/sdk/ios-types/UIKit.js").UITableView) => Promise<import("../../native/apple/sdk/ios-types/UIKit.js").UITableViewDiffableDataSource<number, number>>;
    Link: (_props: import("../platform/groupTypes.js").LinkProps) => never;
    Group: (_props: import("../platform/groupTypes.js").GroupProps) => never;
    GroupBox: (_props: import("../platform/groupTypes.js").GroupBoxProps) => never;
    ViewThatFits: (_props: import("../platform/groupTypes.js").ViewThatFitsProps) => never;
    Overlay: ((_props: import("../platform/groupTypes.js").OverlayProps) => never) & {
        Content: (_props: import("../platform/groupTypes.js").OverlayContentProps) => never;
    };
    ViewSlot: ((_props: import("../platform/groupTypes.js").ViewSlotProps) => never) & {
        Content: (_props: import("../platform/groupTypes.js").OverlayContentProps) => never;
    };
    SwipeActions: ((_props: import("../platform/groupTypes.js").SwipeActionsProps) => never) & {
        Actions: (_props: import("../platform/groupTypes.js").SwipeActionsActionsProps) => never;
    };
    Pager: (_props: import("../platform/groupTypes.js").PagerProps) => never;
    Page: (_props: import("../platform/groupTypes.js").PageProps) => never;
    NavigationStack: (_props: import("../platform/types.js").NavigationStackProps) => never;
    NavigationSplitView: ((_props: import("../platform/types.js").NavigationSplitViewProps) => never) & {
        Sidebar: (_props: import("../platform/types.js").NavigationSplitViewColumnProps) => never;
        Content: (_props: import("../platform/types.js").NavigationSplitViewColumnProps) => never;
        Detail: (_props: import("../platform/types.js").NavigationSplitViewColumnProps) => never;
    };
    Toolbar: ((_props: import("../platform/types.js").ToolbarProps) => never) & {
        Content: (_props: import("../platform/types.js").ToolbarContentProps) => never;
    };
    ToolbarItem: (_props: import("../platform/types.js").ToolbarItemProps) => never;
    ToolbarItemGroup: (_props: import("../platform/types.js").ToolbarItemGroupProps) => never;
    ToolbarSpacer: (_props: import("../platform/types.js").ToolbarSpacerProps) => never;
    DefaultToolbarItem: (_props: import("../platform/types.js").DefaultToolbarItemProps) => never;
    PhaseAnimator: <Phase>(_props: import("../platform/animatorTypes.js").PhaseAnimatorProps<Phase>) => never;
    KeyframeAnimator: <Value extends import("../platform/animatorTypes.js").KeyframeValue>(_props: import("../platform/animatorTypes.js").KeyframeAnimatorProps<Value>) => never;
    KeyframeTrack: typeof import("../platform/keyframes.js").KeyframeTrack;
    LinearKeyframe: typeof import("../platform/keyframes.js").LinearKeyframe;
    SpringKeyframe: typeof import("../platform/keyframes.js").SpringKeyframe;
    CubicKeyframe: typeof import("../platform/keyframes.js").CubicKeyframe;
    MoveKeyframe: typeof import("../platform/keyframes.js").MoveKeyframe;
    withAnimation(_animation: import("../platform/types.js").SDKAnimationValue | null, _body: () => void, _completion?: () => void, _completionCriteria?: import("../platform/types.js").WithAnimationCompletionCriteria): never;
    Map: (_props: import("../platform/mapControls.js").MapWithControlsProps) => never;
    Picker: (_props: import("../platform/pickerChildren.js").PickerWithChildrenProps) => never;
    Color: Readonly<import("../platform/color/ios.types.js").IOSBaseColor & Record<string, string>>;
    CNContactStore: typeof CNContactStore;
    CNContactViewController: typeof CNContactViewController;
    CNMutableContact: typeof CNMutableContact;
    DataScannerViewController: typeof DataScannerViewController;
    MFMailComposeViewController: typeof MFMailComposeViewController;
    MFMessageComposeViewController: typeof MFMessageComposeViewController;
    VNDocumentCameraViewController: typeof VNDocumentCameraViewController;
    presentAlert: typeof nativePresentAlert;
}>;
