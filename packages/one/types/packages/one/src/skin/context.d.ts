import type { SkinShader } from "./SkinShader.js";
import type { Skin } from "./types.js";
import type { SkinMotion } from "./useSkinMotion.js";
import type { ComponentProps } from 'react';
export declare const SkinContext: import("react").Context<Skin | null>;
export declare const SkinShaderContext: import("react").Context<typeof SkinShader | null>;
export declare const SkinMotionContext: import("react").Context<typeof SkinMotion | null>;
export declare function SkinLayerShader(props: ComponentProps<typeof SkinShader>): import("react").FunctionComponentElement<{
    shader: import("./types.js").ShaderLayer;
    state: unknown;
}> | null;
export declare function useSkin(): Skin | null;
