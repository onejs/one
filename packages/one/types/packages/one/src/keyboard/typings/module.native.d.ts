export type KeyboardSubscription = {
    remove(): void;
};
export type KeyboardControllerEvents = 'keyboardWillShow' | 'keyboardDidShow' | 'keyboardWillHide' | 'keyboardDidHide';
export type KeyboardEventData = {
    height: number;
    duration: number;
    timestamp: number;
    target: number;
    type: 'default' | 'email-address' | 'numeric' | 'phone-pad' | 'number-pad' | 'decimal-pad' | 'url' | 'ascii-capable' | 'numbers-and-punctuation' | 'name-phone-pad' | 'twitter' | 'web-search' | 'ascii-capable-number-pad' | 'visible-password';
    appearance: 'dark' | 'light';
};
export type IKeyboardState = {
    isVisible: boolean;
} & KeyboardEventData;
export type KeyboardEventsModule = {
    addListener: (name: KeyboardControllerEvents, cb: (e: KeyboardEventData) => void) => KeyboardSubscription;
};
export type Direction = 'next' | 'prev' | 'current';
export type DismissOptions = {
    keepFocus: boolean;
    animated: boolean;
};
export type KeyboardControllerModule = {
    setDefaultMode: () => void;
    setInputMode: (mode: number) => void;
    preload: () => void;
    setTranslucent: (translucent: boolean) => void;
    dismiss: (options?: Partial<DismissOptions>) => Promise<void>;
    setFocusTo: (direction: Direction) => void;
    isVisible: () => boolean;
    state: () => KeyboardEventData;
};
export type ViewPositionInWindowResult = {
    x: number;
    y: number;
    width: number;
    height: number;
};
export type KeyboardControllerNativeModule = {
    setDefaultMode: () => void;
    setInputMode: (mode: number) => void;
    preload: () => void;
    setTranslucent: (translucent: boolean) => void;
    dismiss: (keepFocus: boolean, animated: boolean) => void;
    setFocusTo: (direction: Direction) => void;
    viewPositionInWindow: (viewTag: number) => Promise<ViewPositionInWindowResult>;
    readonly keyboardBorderRadius: number;
};
