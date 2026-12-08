import { androidControls } from "../platform/androidControls.js";
import { MaterialColor } from "../platform/color/materialColor.ui.android.js";
export declare const Android: Readonly<typeof androidControls & {
    Color: typeof MaterialColor;
}>;
