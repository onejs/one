import { type ReactNode } from 'react';
import type { ColorValue, StyleProp, TextStyle } from "../style/nativeStyleTypes.js";
import type { ScreenEntry, ScreenOptions } from "./Stack.js";
import type { BarImageSource } from "./uikitStackTypes.js";
import type { HeaderSearchOptions, UIKitStackOptions } from "./uikitStackTypes.js";
type HeaderStyle = {
    backgroundColor?: ColorValue;
    shadowColor?: 'transparent';
    color?: ColorValue;
};
type TitleStyle = Pick<TextStyle, 'color' | 'fontFamily' | 'fontSize' | 'fontWeight'>;
type AlignedTitleStyle = TitleStyle & {
    textAlign?: 'left' | 'center';
};
type HeaderTitleProps = {
    children?: string;
    large?: boolean;
    style?: StyleProp<AlignedTitleStyle>;
    largeStyle?: StyleProp<TitleStyle>;
};
export type StackHeaderProps = {
    children?: ReactNode;
    hidden?: boolean;
    blurEffect?: UIKitStackOptions['headerBlurEffect'];
    style?: StyleProp<HeaderStyle>;
    largeStyle?: StyleProp<Omit<HeaderStyle, 'color'>>;
};
type HeaderSideProps = {
    children?: ReactNode;
    asChild?: boolean;
};
type BackButtonProps = {
    children?: string;
    displayMode?: 'default' | 'generic' | 'minimal';
    hidden?: boolean;
    src?: BarImageSource;
    style?: UIKitStackOptions['headerBackTitleStyle'];
    withMenu?: boolean;
};
declare function Left(_props: HeaderSideProps): null;
declare function Right(_props: HeaderSideProps): null;
declare function BackButton(_props: BackButtonProps): null;
declare function Title(_props: HeaderTitleProps): null;
declare function Header(_props: StackHeaderProps): null;
export declare function StackSearchBar(_props: HeaderSearchOptions): null;
export declare const StackHeader: typeof Header & {
    Title: typeof Title;
    Left: typeof Left;
    Right: typeof Right;
    BackButton: typeof BackButton;
    SearchBar: typeof StackSearchBar;
};
export declare function stackHeaderOptions(options: ScreenOptions, header: StackHeaderProps): ScreenOptions;
export type { BackButtonProps as StackHeaderBackButtonProps, HeaderSideProps as StackHeaderLeftProps, HeaderSideProps as StackHeaderRightProps, HeaderSearchOptions as StackHeaderSearchBarProps, HeaderTitleProps as StackHeaderTitleProps, };
export declare function StackRouteHeader({ render, screen, previous, }: {
    render: NonNullable<ScreenOptions['header']>;
    screen: ScreenEntry;
    previous?: ScreenEntry;
}): ReactNode;
