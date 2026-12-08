import { type ReactElement, type ReactNode } from 'react';
import type { CSSProperties } from "../jsx.js";
import type { Skin } from "./types.js";
export { loadSkinBundle } from "./bundle.js";
export { useSkin } from "./context.js";
export { Skinned, type SkinnedState } from "./Skinned.js";
export { defineSkin } from "./compile.js";
export { useSkinMotion } from "./useSkinMotion.js";
export type * from "./types.js";
type SkinProviderProps = {
    skin: Skin | null | undefined;
    children?: ReactNode;
};
export declare function SkinProvider({ skin, children }: SkinProviderProps): ReactElement;
export declare function SkinText({ font, text, style, className, }: {
    font: string;
    text: string;
    style?: CSSProperties;
    className?: string;
}): ReactElement;
