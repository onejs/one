import { type NumericField } from "../world.js";
export declare const Skin: import("../world.js").DataComponent<{
    skeleton: import("../world.js").AssetField;
}>;
export declare const Player: import("../world.js").DataComponent<{
    clip: import("../world.js").AssetField;
    time: NumericField<"f32">;
    speed: NumericField<"f32">;
    weight: NumericField<"f32">;
    loop: import("../world.js").BoolField;
    playing: import("../world.js").BoolField;
}>;
export declare const Blend: import("../world.js").DataComponent<{
    to: import("../world.js").AssetField;
    duration: NumericField<"f32">;
    elapsed: NumericField<"f32">;
}>;
export declare function installAnimation(): void;
