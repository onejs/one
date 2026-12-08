import { VideoPlayer } from "./VideoPlayer.android.js";
import { WebView } from "./WebView.android.js";
export declare const androidControls: {
    MaterialTheme: ({ children, colorScheme }: import("./composeTypes.js").ComposeMaterialThemeProps) => import("react").JSX.Element;
    BasicAlertDialog: ({ children, onDismissRequest, properties, ...props }: import("./composeTypes.js").ComposeBasicAlertDialogProps) => import("react").JSX.Element;
    HorizontalCenteredHeroCarousel: (props: import("./composeTypes.js").ComposeHorizontalCenteredHeroCarouselProps) => import("react").ReactNode;
    HorizontalMultiBrowseCarousel: (props: import("./composeTypes.js").ComposeHorizontalMultiBrowseCarouselProps) => import("react").ReactNode;
    HorizontalUncontainedCarousel: (props: import("./composeTypes.js").ComposeHorizontalUncontainedCarouselProps) => import("react").ReactNode;
    DateRangePicker: (props: import("./composeTypes.js").ComposeDateRangePickerProps) => import("react").JSX.Element;
    DateRangePickerDialog: (props: import("./composeTypes.js").ComposeDateRangePickerDialogProps) => import("react").JSX.Element;
    HorizontalFloatingToolbar: (({ children, variant, colors, ...props }: import("./composeTypes.js").ComposeHorizontalFloatingToolbarProps) => import("react").JSX.Element) & {
        FloatingActionButton: ({ children, onPress, ...props }: import("./composeTypes.js").ComposeToolbarFabProps) => import("react").JSX.Element;
    };
    Shape: {
        Star: ({ cornerRadii, color, cornerRounding, smoothing, verticesCount, innerRadius, radius, ...props }: import("./composeTypes.js").ComposeShapeProps) => import("react").JSX.Element;
        PillStar: ({ cornerRadii, color, cornerRounding, smoothing, verticesCount, innerRadius, radius, ...props }: import("./composeTypes.js").ComposeShapeProps) => import("react").JSX.Element;
        Pill: ({ cornerRadii, color, cornerRounding, smoothing, verticesCount, innerRadius, radius, ...props }: import("./composeTypes.js").ComposeShapeProps) => import("react").JSX.Element;
        Circle: ({ cornerRadii, color, cornerRounding, smoothing, verticesCount, innerRadius, radius, ...props }: import("./composeTypes.js").ComposeShapeProps) => import("react").JSX.Element;
        Rectangle: ({ cornerRadii, color, cornerRounding, smoothing, verticesCount, innerRadius, radius, ...props }: import("./composeTypes.js").ComposeShapeProps) => import("react").JSX.Element;
        Polygon: ({ cornerRadii, color, cornerRounding, smoothing, verticesCount, innerRadius, radius, ...props }: import("./composeTypes.js").ComposeShapeProps) => import("react").JSX.Element;
        RoundedCorner: ({ cornerRadii, color, cornerRounding, smoothing, verticesCount, innerRadius, radius, ...props }: import("./composeTypes.js").ComposeShapeProps) => import("react").JSX.Element;
    };
    Column: ({ children, horizontalAlignment, verticalArrangement, spacing, ...props }: import("./composeTypes.js").ComposeColumnProps) => import("react").JSX.Element;
    Row: ({ children, verticalAlignment, horizontalArrangement, spacing, ...props }: import("./composeTypes.js").ComposeRowProps) => import("react").JSX.Element;
    Spacer: (props: import("./composeTypes.js").ComposeSpacerProps) => import("react").JSX.Element;
    FlowRow: ({ children, horizontalArrangement, verticalArrangement, ...props }: import("./composeTypes.js").ComposeFlowRowProps) => import("react").JSX.Element;
    Box: ({ children, contentAlignment, ...props }: import("./composeTypes.js").ComposeBoxProps) => import("react").JSX.Element;
    Badge: ({ children, containerColor, contentColor, ...props }: import("./composeTypes.js").ComposeBadgeProps) => import("react").JSX.Element;
    BadgedBox: (({ children, ...props }: import("./composeTypes.js").ComposeBadgedBoxProps) => import("react").JSX.Element) & {
        Badge: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    ListItem: (({ children, colors, tonalElevation, shadowElevation, ...props }: import("./composeTypes.js").ComposeListItemProps) => import("react").JSX.Element) & {
        HeadlineContent: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        OverlineContent: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        SupportingContent: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        LeadingContent: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        TrailingContent: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    Card: (props: import("./composeTypes.js").ComposeCardProps) => import("react").JSX.Element;
    ElevatedCard: (props: import("./composeTypes.js").ComposeElevatedCardProps) => import("react").JSX.Element;
    OutlinedCard: (props: import("./composeTypes.js").ComposeOutlinedCardProps) => import("react").JSX.Element;
    Surface: ({ children, color, contentColor, tonalElevation, shadowElevation, border, enabled, selected, checked, onClick, onCheckedChange, revision, ...props }: import("./composeTypes.js").ComposeSurfaceProps) => import("react").JSX.Element;
    HorizontalDivider: ({ thickness, color, ...props }: import("./composeTypes.js").ComposeDividerProps) => import("react").JSX.Element;
    VerticalDivider: ({ thickness, color, ...props }: import("./composeTypes.js").ComposeDividerProps) => import("react").JSX.Element;
    FilterChip: ((props: import("./composeTypes.js").ComposeFilterChipProps) => import("react").JSX.Element) & {
        Label: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        LeadingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        TrailingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    AssistChip: ((props: import("./composeTypes.js").ComposeAssistChipProps) => import("react").JSX.Element) & {
        Label: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        LeadingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        TrailingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    InputChip: ((props: import("./composeTypes.js").ComposeInputChipProps) => import("react").JSX.Element) & {
        Label: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        Avatar: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        TrailingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    SuggestionChip: ((props: import("./composeTypes.js").ComposeSuggestionChipProps) => import("react").JSX.Element) & {
        Label: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        Icon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    Text: ({ text, fontSize, fontWeight, textAlign, maxLines, ...props }: import("./composeTypes.js").ComposeTextProps) => import("react").JSX.Element;
    Icon: (props: import("./composeTypes.js").ComposeIconProps) => import("react").JSX.Element;
    Button: ({ label, disabled, variant, tone, icon, iconFilled, onPress, ...props }: import("./composeTypes.js").ComposeButtonProps) => import("react").JSX.Element;
    IconButton: (props: import("./composeTypes.js").ComposeIconButtonProps) => import("react").JSX.Element;
    FilledIconButton: (props: import("./composeTypes.js").ComposeIconButtonProps) => import("react").JSX.Element;
    FilledTonalIconButton: (props: import("./composeTypes.js").ComposeIconButtonProps) => import("react").JSX.Element;
    OutlinedIconButton: (props: import("./composeTypes.js").ComposeIconButtonProps) => import("react").JSX.Element;
    FloatingActionButton: ((props: import("./composeTypes.js").ComposeFloatingActionButtonProps) => import("react").JSX.Element) & {
        Icon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    SmallFloatingActionButton: ((props: import("./composeTypes.js").ComposeFloatingActionButtonProps) => import("react").JSX.Element) & {
        Icon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    LargeFloatingActionButton: ((props: import("./composeTypes.js").ComposeFloatingActionButtonProps) => import("react").JSX.Element) & {
        Icon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    ExtendedFloatingActionButton: ((props: import("./composeTypes.js").ComposeExtendedFloatingActionButtonProps) => import("react").JSX.Element) & {
        Icon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        Text: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    ToggleButton: (props: import("./composeTypes.js").ComposeToggleButtonProps) => import("react").JSX.Element;
    IconToggleButton: (props: import("./composeTypes.js").ComposeToggleButtonProps) => import("react").JSX.Element;
    FilledIconToggleButton: (props: import("./composeTypes.js").ComposeToggleButtonProps) => import("react").JSX.Element;
    OutlinedIconToggleButton: (props: import("./composeTypes.js").ComposeToggleButtonProps) => import("react").JSX.Element;
    SingleChoiceSegmentedButtonRow: ({ children, ...props }: import("./composeTypes.js").ComposeSegmentedButtonRowProps) => import("react").JSX.Element;
    MultiChoiceSegmentedButtonRow: ({ children, ...props }: import("./composeTypes.js").ComposeSegmentedButtonRowProps) => import("react").JSX.Element;
    SegmentedButton: ({ children, selected, checked, enabled, colors, onClick, onCheckedChange, revision, ...props }: import("./composeTypes.js").ComposeSegmentedButtonProps) => import("react").JSX.Element;
    Switch: ({ isOn, disabled, label, colors, onIsOnChange, revision, ...props }: import("./composeTypes.js").ComposeSwitchProps) => import("react").JSX.Element;
    Checkbox: ({ value, disabled, onCheckedChange, revision, colors, ...props }: import("./composeTypes.js").ComposeCheckboxProps) => import("react").JSX.Element;
    RadioButton: ({ selected, disabled, onClick, colors, ...props }: import("./composeTypes.js").ComposeRadioButtonProps) => import("react").JSX.Element;
    TextField: ({ text, onTextChange, revision, label, placeholder, disabled, variant, keyboardType, secureText, focused, focusRevision, onFocusChange, imeAction, onSubmit, maxLength, multiline, capitalization, autoCorrect, textAlign, ...props }: import("./composeTypes.js").ComposeTextFieldProps) => import("react").JSX.Element;
    Slider: ({ value, onValueChange, revision, minimumValue, maximumValue, lowerLimit, upperLimit, step, disabled, colors, ...props }: import("./composeTypes.js").ComposeSliderProps) => import("react").JSX.Element;
    AlertDialog: ({ visible, title, message, confirmLabel, dismissLabel, onConfirm, onDismiss, ...props }: import("./composeTypes.js").ComposeAlertDialogProps) => import("react").JSX.Element;
    Dialog: ({ children, visible, onDismiss, ...props }: import("./composeTypes.js").ComposeDialogProps) => import("react").JSX.Element;
    LazyColumn: ({ children, horizontalAlignment, verticalArrangement, contentPadding, ...props }: import("./composeTypes.js").ComposeLazyColumnProps) => import("react").JSX.Element;
    LazyRow: ({ children, verticalAlignment, horizontalArrangement, contentPadding, ...props }: import("./composeTypes.js").ComposeLazyRowProps) => import("react").JSX.Element;
    Image: ({ source, contentScale, alignment, contentDescription, tint, alpha, onLoad, onError, accessibilityLabel, ...props }: import("./composeTypes.js").ComposeImageProps) => import("react").JSX.Element;
    Snackbar: ({ containerColor, contentColor, actionColor, actionContentColor, dismissActionContentColor, actionOnNewLine, ...props }: import("./composeTypes.js").ComposeSnackbarProps) => import("react").JSX.Element;
    SnackbarHost: import("react").ForwardRefExoticComponent<import("./composeTypes.js").ComposeNodeProps & import("react").RefAttributes<import("./composeTypes.js").ComposeSnackbarHostRef>>;
    ModalBottomSheet: import("react").ForwardRefExoticComponent<import("./composeTypes.js").ComposeModalBottomSheetProps & import("react").RefAttributes<import("./composeTypes.js").ComposeModalBottomSheetRef>> & {
        DragHandle: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    NavigationBar: ({ children, containerColor, contentColor, tonalElevation, ...props }: import("./composeTypes.js").ComposeNavigationBarProps) => import("react").JSX.Element;
    NavigationBarItem: ({ selected, onClick, label, icon, iconFilled, enabled, alwaysShowLabel, colors, ...props }: import("./composeTypes.js").ComposeNavigationBarItemProps) => import("react").JSX.Element;
    SearchBar: ((props: import("./composeTypes.js").ComposeSearchBarProps) => import("react").JSX.Element) & {
        LeadingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        TrailingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    DockedSearchBar: ((props: import("./composeTypes.js").ComposeSearchBarProps) => import("react").JSX.Element) & {
        LeadingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
        TrailingIcon: ({ children }: {
            children: import("react").ReactNode;
        }) => import("react").JSX.Element;
    };
    DropdownMenu: ({ children, expanded, onDismissRequest, containerColor, ...props }: import("./composeTypes.js").ComposeDropdownMenuProps) => import("react").JSX.Element;
    DropdownMenuItem: ({ text, onClick, enabled, leadingIcon, trailingIcon, iconFilled, colors, ...props }: import("./composeTypes.js").ComposeDropdownMenuItemProps) => import("react").JSX.Element;
    ExposedDropdownMenuBox: ({ children, expanded, onExpandedChange, expandedRevision, value, placeholder, enabled, ...props }: import("./composeTypes.js").ComposeExposedDropdownMenuBoxProps) => import("react").JSX.Element;
    PullToRefreshBox: ({ children, isRefreshing, onRefresh, enabled, ...props }: import("./composeTypes.js").ComposePullToRefreshBoxProps) => import("react").JSX.Element;
    TooltipBox: ({ children, text, title, enabled, ...props }: import("./composeTypes.js").ComposeTooltipBoxProps) => import("react").JSX.Element;
    AnimatedVisibility: ({ children, visible, enter, exit, ...props }: import("./composeTypes.js").ComposeAnimatedVisibilityProps) => import("react").JSX.Element;
    ProgressIndicator: ({ variant, progress, color, trackColor, strokeCap, gapSize, strokeWidth, drawStopIndicator, stopSize, amplitude, wavelength, waveSpeed, ...props }: import("./composeTypes.js").ComposeProgressIndicatorProps) => import("react").JSX.Element;
    LinearProgressIndicator: (props: {
        testID?: string;
        accessibilityLabel?: string;
        accessibilityState?: {
            busy?: boolean;
            checked?: boolean | 'mixed';
            disabled?: boolean;
            expanded?: boolean;
            selected?: boolean;
        };
        accessibilityValue?: {
            min?: number;
            max?: number;
            now?: number;
            text?: string;
        };
        accessibilityRole?: import("./composeTypes.js").ComposeAccessibilityRole;
        style?: import("../style/nativeStyleTypes.js").StyleProp<import("../style/nativeStyleTypes.js").ViewStyle> | undefined;
        composeStyle?: import("./composeTypes.js").ComposeStyle;
        progress?: number | null;
        color?: import("../style/nativeStyleTypes.js").ColorValue;
        trackColor?: import("../style/nativeStyleTypes.js").ColorValue;
        strokeCap?: import("./composeTypes.js").ComposeProgressStrokeCap;
        gapSize?: number;
        strokeWidth?: number;
        drawStopIndicator?: import("./composeTypes.js").ComposeProgressStopIndicator;
        stopSize?: number;
        amplitude?: number;
        wavelength?: number;
        waveSpeed?: number;
    }) => import("react").JSX.Element;
    CircularProgressIndicator: (props: {
        testID?: string;
        accessibilityLabel?: string;
        accessibilityState?: {
            busy?: boolean;
            checked?: boolean | 'mixed';
            disabled?: boolean;
            expanded?: boolean;
            selected?: boolean;
        };
        accessibilityValue?: {
            min?: number;
            max?: number;
            now?: number;
            text?: string;
        };
        accessibilityRole?: import("./composeTypes.js").ComposeAccessibilityRole;
        style?: import("../style/nativeStyleTypes.js").StyleProp<import("../style/nativeStyleTypes.js").ViewStyle> | undefined;
        composeStyle?: import("./composeTypes.js").ComposeStyle;
        progress?: number | null;
        color?: import("../style/nativeStyleTypes.js").ColorValue;
        trackColor?: import("../style/nativeStyleTypes.js").ColorValue;
        strokeCap?: import("./composeTypes.js").ComposeProgressStrokeCap;
        gapSize?: number;
        strokeWidth?: number;
        drawStopIndicator?: import("./composeTypes.js").ComposeProgressStopIndicator;
        stopSize?: number;
        amplitude?: number;
        wavelength?: number;
        waveSpeed?: number;
    }) => import("react").JSX.Element;
    LinearWavyProgressIndicator: (props: {
        testID?: string;
        accessibilityLabel?: string;
        accessibilityState?: {
            busy?: boolean;
            checked?: boolean | 'mixed';
            disabled?: boolean;
            expanded?: boolean;
            selected?: boolean;
        };
        accessibilityValue?: {
            min?: number;
            max?: number;
            now?: number;
            text?: string;
        };
        accessibilityRole?: import("./composeTypes.js").ComposeAccessibilityRole;
        style?: import("../style/nativeStyleTypes.js").StyleProp<import("../style/nativeStyleTypes.js").ViewStyle> | undefined;
        composeStyle?: import("./composeTypes.js").ComposeStyle;
        progress?: number | null;
        color?: import("../style/nativeStyleTypes.js").ColorValue;
        trackColor?: import("../style/nativeStyleTypes.js").ColorValue;
        strokeCap?: import("./composeTypes.js").ComposeProgressStrokeCap;
        gapSize?: number;
        strokeWidth?: number;
        drawStopIndicator?: import("./composeTypes.js").ComposeProgressStopIndicator;
        stopSize?: number;
        amplitude?: number;
        wavelength?: number;
        waveSpeed?: number;
    }) => import("react").JSX.Element;
    CircularWavyProgressIndicator: (props: {
        testID?: string;
        accessibilityLabel?: string;
        accessibilityState?: {
            busy?: boolean;
            checked?: boolean | 'mixed';
            disabled?: boolean;
            expanded?: boolean;
            selected?: boolean;
        };
        accessibilityValue?: {
            min?: number;
            max?: number;
            now?: number;
            text?: string;
        };
        accessibilityRole?: import("./composeTypes.js").ComposeAccessibilityRole;
        style?: import("../style/nativeStyleTypes.js").StyleProp<import("../style/nativeStyleTypes.js").ViewStyle> | undefined;
        composeStyle?: import("./composeTypes.js").ComposeStyle;
        progress?: number | null;
        color?: import("../style/nativeStyleTypes.js").ColorValue;
        trackColor?: import("../style/nativeStyleTypes.js").ColorValue;
        strokeCap?: import("./composeTypes.js").ComposeProgressStrokeCap;
        gapSize?: number;
        strokeWidth?: number;
        drawStopIndicator?: import("./composeTypes.js").ComposeProgressStopIndicator;
        stopSize?: number;
        amplitude?: number;
        wavelength?: number;
        waveSpeed?: number;
    }) => import("react").JSX.Element;
    LoadingIndicator: ({ progress, color, ...props }: import("./composeTypes.js").ComposeLoadingIndicatorProps) => import("react").JSX.Element;
    ContainedLoadingIndicator: ({ progress, color, containerColor, ...props }: import("./composeTypes.js").ComposeContainedLoadingIndicatorProps) => import("react").JSX.Element;
    DatePicker: ({ selection, onSelectionChange, revision, minimumDate, maximumDate, variant, showModeToggle, color, colors, ...props }: import("./composeTypes.js").ComposeDatePickerProps) => import("react").JSX.Element;
    TimePicker: ({ selection, onSelectionChange, revision, is24Hour, variant, color, colors, ...props }: import("./composeTypes.js").ComposeTimePickerProps) => import("react").JSX.Element;
    DatePickerDialog: ({ visible, selection, onConfirm, onDismiss, confirmLabel, dismissLabel, minimumDate, maximumDate, variant, showModeToggle, color, colors, ...props }: import("./composeTypes.js").ComposeDatePickerDialogProps) => import("react").JSX.Element;
    TimePickerDialog: ({ visible, selection, onConfirm, onDismiss, confirmLabel, dismissLabel, is24Hour, variant, color, colors, ...props }: import("./composeTypes.js").ComposeTimePickerDialogProps) => import("react").JSX.Element;
    VideoPlayer: typeof VideoPlayer;
    WebView: typeof WebView;
    openFile: (uri: string, mimeType?: string) => Promise<void>;
};
