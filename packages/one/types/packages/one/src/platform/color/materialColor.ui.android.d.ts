import type { AndroidDynamicMaterialColorType } from "./android.dynamic.types.js";
import type { AndroidStaticMaterialColorType } from "./android.material.types.js";

export declare const MaterialColor: Readonly<{
    material: Readonly<AndroidStaticMaterialColorType>;
    dynamic: Readonly<AndroidDynamicMaterialColorType>;
}>;
