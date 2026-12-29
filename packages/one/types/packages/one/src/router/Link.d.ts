import { type ComponentPropsWithRef, type MouseEvent } from 'react';
import { resolveHref, type NavigationTarget, type SearchUpdate } from "./navigation.js";
import type { Href } from "./routeTypes.js";
export type LinkProps<T extends string | object = string> = Omit<ComponentPropsWithRef<'a'>, 'href'> & {
    href: Href<T>;
    asChild?: boolean;
    replace?: boolean;
    push?: boolean;
    prefetch?: boolean | 'code';
    scroll?: boolean;
    mask?: Href;
    zoom?: string;
    searchParams?: SearchUpdate;
    disabled?: boolean;
    'data-testid'?: string;
};
export declare function useLinkTo({ href, replace, mask, }: {
    href: string;
    replace?: boolean;
    mask?: string;
}): {
    href: string;
    role: 'link';
    onClick: (event?: MouseEvent<HTMLAnchorElement>) => void;
};
declare function LinkComponent<T extends string | object>({ href, asChild, replace, push, prefetch, scroll, mask, zoom, searchParams, disabled, children, onClick, onMouseEnter, target, className, style, ...props }: LinkProps<T>): import("react").JSX.Element;
export declare const Link: typeof LinkComponent & {
    resolveHref: typeof resolveHref;
};
export declare function Redirect({ href }: {
    href: NavigationTarget;
}): null;
export {};
