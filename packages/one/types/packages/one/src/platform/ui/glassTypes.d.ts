import type { CSSProperties } from "../../jsx.js";
import type { SkinnedState } from "../../skin/Skinned.js";
import type { ComponentPropsWithoutRef } from 'react';
export type GlassProps = Omit<ComponentPropsWithoutRef<'div'>, 'style'> & {
    style?: CSSProperties;
    variant?: 'regular' | 'clear';
    interactive?: boolean;
    tint?: string;
    skin?: string;
    skinState?: SkinnedState;
};
