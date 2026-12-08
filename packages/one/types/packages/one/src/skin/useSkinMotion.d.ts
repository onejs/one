import { type ReactElement } from 'react';
export declare function useSkinMotion(role: string, target: number): number;
export declare function SkinMotion({ role, target, children, }: {
    role: string;
    target: number;
    children: (value: number) => ReactElement;
}): ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
