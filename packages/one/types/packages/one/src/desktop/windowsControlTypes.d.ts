import type { CSSProperties, ReactElement } from 'react';
export type WindowsControlLayout = {
    style?: CSSProperties;
    id?: string;
};
type ButtonProps = WindowsControlLayout & {
    label: string;
    disabled?: boolean;
    onPress?: () => void;
};
type ToggleProps = WindowsControlLayout & {
    label: string;
    value: boolean;
    disabled?: boolean;
    onChange?: (value: boolean) => void;
};
type ScrollProps = WindowsControlLayout & {
    text: string;
    label?: string;
    onScroll?: (offset: number) => void;
};
type MenuProps = WindowsControlLayout & {
    label: string;
    items: readonly string[];
    disabled?: boolean;
    onSelect?: (index: number) => void;
};
export type WindowsControls = {
    Button(props: ButtonProps): ReactElement;
    Toggle(props: ToggleProps): ReactElement;
    Scroll(props: ScrollProps): ReactElement;
    Menu(props: MenuProps): ReactElement;
};
export {};
